
#include <stdio.h>
#include "sdkconfig.h"
#include "esp_timer.h"
#include "flint_utf8.h"
#include "esp_heap_caps.h"
#include "../heap_private.h"
#include "flint_system_api.h"
#include "freertos/FreeRTOS.h"
#include "driver/usb_serial_jtag.h"
#include "esp_rom_sys.h"
#include "esp_memory_utils.h"
#include <string.h>

/* ------------------------------------------------------------------------------------------ */
/* VM allocator. The JVM allocates huge numbers of tiny blocks (every Java object is a header +
 * field array, every String a char[] ...). ESP-IDF's general heap costs ~5 us per malloc/free
 * on this chip, which made `new` ~25 us. Blocks up to POOL_MAX come from per-size-class free
 * lists carved out of big slabs (O(1) pop/push under a short spinlock); larger ones go to the
 * system heap. Every block carries an 8-byte header (size class), keeping 8-byte alignment.
 * Pool memory is recycled by class and never returned to the system heap. */
#define POOL_MAX     2048u
#define POOL_HDR     8u
#define POOL_LARGE   0xFFFFu
#define POOL_MAGIC   0xB10Cu
#define POOL_SLAB    (16u * 1024u)

typedef struct { uint16_t cls; uint16_t magic; uint32_t info; } PoolHdr;   /* info: large -> offset to raw */

static const uint16_t poolSize[] = {    /* block sizes INCLUDING the header */
    16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 448, 512,
    640, 768, 896, 1024, 1280, 1536, 1792, 2048,
};
#define POOL_NCLS (sizeof(poolSize) / sizeof(poolSize[0]))
static uint8_t poolClassOf[POOL_MAX / 8 + 1];       /* (total + 7) / 8 -> class */
static void *poolFree[POOL_NCLS];
static portMUX_TYPE poolMux = portMUX_INITIALIZER_UNLOCKED;
static bool poolReady;

static void poolInit(void) {
    uint32_t c = 0;
    for(uint32_t i = 0; i <= POOL_MAX / 8; i++) {
        while(poolSize[c] < i * 8) c++;
        poolClassOf[i] = (uint8_t)c;
    }
    poolReady = true;
}

static bool poolRefill(uint32_t c) {
    uint32_t bs = poolSize[c];
    uint32_t n = POOL_SLAB / bs;
    if(n < 8) n = 8;
    uint8_t *raw = (uint8_t *)::malloc(n * bs + 8);
    if(raw == NULL) return false;
    uint8_t *p = (uint8_t *)(((uintptr_t)raw + 7) & ~(uintptr_t)7);
    /* chain the new blocks, then splice the chain onto the free list in one go */
    for(uint32_t i = 0; i + 1 < n; i++) *(void **)(p + i * bs) = p + (i + 1) * bs;
    portENTER_CRITICAL(&poolMux);
    *(void **)(p + (n - 1) * bs) = poolFree[c];
    poolFree[c] = p;
    portEXIT_CRITICAL(&poolMux);
    return true;
}

void *FlintAPI::System::malloc(uint32_t size) {
    if(!poolReady) poolInit();
    uint32_t total = size + POOL_HDR;
    if(total > POOL_MAX) {
        /* large: [raw .. pad][offset to raw:4][PoolHdr:8][data], info = requested size */
        uint8_t *raw = (uint8_t *)::malloc(total + 16);
        if(raw == NULL) return NULL;
        uint8_t *p = (uint8_t *)(((uintptr_t)raw + POOL_HDR + 4 + 7) & ~(uintptr_t)7);
        PoolHdr *h = (PoolHdr *)(p - POOL_HDR);
        h->cls = POOL_LARGE; h->magic = POOL_MAGIC; h->info = size;
        *(uint32_t *)(p - POOL_HDR - 4) = (uint32_t)(p - raw);
        return p;
    }
    uint32_t c = poolClassOf[(total + 7) >> 3];
    for(int tries = 0; tries < 2; tries++) {
        portENTER_CRITICAL(&poolMux);
        void *blk = poolFree[c];
        if(blk != NULL) poolFree[c] = *(void **)blk;
        portEXIT_CRITICAL(&poolMux);
        if(blk != NULL) {
            PoolHdr *h = (PoolHdr *)blk;
            h->cls = (uint16_t)c; h->magic = POOL_MAGIC; h->info = size;
            return (uint8_t *)blk + POOL_HDR;
        }
        if(!poolRefill(c)) return NULL;
    }
    return NULL;
}

/* Internal RAM if at least INTERNAL_RESERVE stays free, otherwise wherever malloc() puts it. */
#define INTERNAL_RESERVE (200u * 1024u)
void *FlintAPI::System::mallocFast(uint32_t size) {
    uint32_t total = size + POOL_HDR;
    if(total <= POOL_MAX || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < total + INTERNAL_RESERVE) return FlintAPI::System::malloc(size);
    uint8_t *raw = (uint8_t *)heap_caps_malloc(total + 16, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if(raw == NULL) return FlintAPI::System::malloc(size);
    uint8_t *p = (uint8_t *)(((uintptr_t)raw + POOL_HDR + 4 + 7) & ~(uintptr_t)7);
    PoolHdr *h = (PoolHdr *)(p - POOL_HDR);
    h->cls = POOL_LARGE; h->magic = POOL_MAGIC; h->info = size;
    *(uint32_t *)(p - POOL_HDR - 4) = (uint32_t)(p - raw);
    return p;
}

void FlintAPI::System::free(void *p) {
    if(p == NULL) return;
    PoolHdr *h = (PoolHdr *)((uint8_t *)p - POOL_HDR);
    if(h->magic != POOL_MAGIC) return;              /* not ours / double free: leak rather than corrupt */
    h->magic = 0;
    if(h->cls == POOL_LARGE) { ::free((uint8_t *)p - *(uint32_t *)((uint8_t *)p - POOL_HDR - 4)); return; }
    uint32_t c = h->cls;
    portENTER_CRITICAL(&poolMux);
    *(void **)h = poolFree[c];
    poolFree[c] = h;
    portEXIT_CRITICAL(&poolMux);
}

void *FlintAPI::System::realloc(void *p, uint32_t size) {
    if(p == NULL) return FlintAPI::System::malloc(size);
    PoolHdr *h = (PoolHdr *)((uint8_t *)p - POOL_HDR);
    uint32_t old = h->info;                          /* requested size, pool or large */
    uint32_t cap = (h->cls == POOL_LARGE) ? old : poolSize[h->cls] - POOL_HDR;
    if(size <= cap) { if(h->cls != POOL_LARGE) h->info = size; return p; }
    void *n = FlintAPI::System::malloc(size);
    if(n == NULL) return NULL;
    memcpy(n, p, old < size ? old : size);
    FlintAPI::System::free(p);
    return n;
}

/* Chunks of the object heap. */
void *FlintAPI::System::mallocPages(uint32_t size) {
#if CONFIG_SPIRAM
    void *p = heap_caps_aligned_alloc(size, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(p != NULL) return p;
#endif
    return heap_caps_aligned_alloc(size, size, MALLOC_CAP_8BIT);
}

void *FlintAPI::System::mallocDma(uint32_t size) {
    return heap_caps_aligned_alloc(128, size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void FlintAPI::System::freePages(void *p) {
    heap_caps_free(p);
}

void FlintAPI::System::memoryInfo(uint32_t *total, uint32_t *free) {
    *total = heap_caps_get_total_size(MALLOC_CAP_DEFAULT);
    *free = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
}

void FlintAPI::System::consoleWrite(uint8_t *utf8, uint32_t length) {
    /* NON-BLOCKING write to USB-Serial-JTAG (timeout 0). The blocking version (50ms timeout)
     * stalled the game thread on every log line once the host couldn't drain the TX buffer
     * fast enough under render load — which LOOKED like a freeze. Dropping output when the
     * buffer is full keeps the game running at full speed. */
    usb_serial_jtag_write_bytes((const char *)utf8, length, 0);
}

/* SPSC ring buffer for typed console input (producer: debugger RX task; consumer: the VM
 * input thread via board.Lcd.readKey()). Guarded by a portMUX so it is safe across cores. */
static portMUX_TYPE keyInMux = portMUX_INITIALIZER_UNLOCKED;
#define KEY_IN_BUF_SIZE 64
static uint8_t keyInBuf[KEY_IN_BUF_SIZE];
static volatile uint32_t keyInHead = 0, keyInTail = 0;

void FlintAPI::System::consoleInputPush(const uint8_t *data, uint32_t length) {
    portENTER_CRITICAL(&keyInMux);
    for(uint32_t i = 0; i < length; i++) {
        uint32_t next = (keyInHead + 1) % KEY_IN_BUF_SIZE;
        if(next == keyInTail) break;   /* full: drop the rest */
        keyInBuf[keyInHead] = data[i];
        keyInHead = next;
    }
    portEXIT_CRITICAL(&keyInMux);
}

int FlintAPI::System::consoleInputPop(void) {
    int ret = -1;
    portENTER_CRITICAL(&keyInMux);
    if(keyInTail != keyInHead) {
        ret = keyInBuf[keyInTail];
        keyInTail = (keyInTail + 1) % KEY_IN_BUF_SIZE;
    }
    portEXIT_CRITICAL(&keyInMux);
    return ret;
}

int64_t FlintAPI::System::getTimeNanos(void) {
    return esp_timer_get_time() * 1000;
}

int64_t FlintAPI::System::getTimeMillis(void) {
    return esp_timer_get_time() / 1000;
}

const char *FlintAPI::System::getClassPath(uint32_t index) {
    static const char *jars[] = {
        "/lib/java.base.jar",
        "/lib/flint.io.jar",
        "/lib/flint.net.jar",
        "/lib/flint.drawing.jar",
        "/lib/midp.jar",        /* MIDP/CLDC shim (javax.microedition.*, board.Lcd) */
    };
    if(index < LENGTH(jars))
        return jars[index];
    return NULL;        
}
