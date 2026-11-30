/*
 * Fast reads of the flash file system.
 *
 * esp_flash_read() moves 64 bytes per SPI transaction: about 1 MB/s here, 1.5 s just to load the Java
 * library. Mapped through the cache the same flash delivers more than 20 MB/s. With code and rodata in
 * PSRAM (CONFIG_SPIRAM_XIP_FROM_PSRAM) the cache stays on while the flash is being written, so a
 * mapped read must never overlap an erase or a write: all of them go through one mutex. (Nothing
 * else writes to this flash: NVS and the wear levelling layer use these same functions.)
 *
 * Hooked in with the linker's --wrap (see CMakeLists.txt).
 */
#include <string.h>

#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

esp_err_t __real_esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t size);
esp_err_t __real_esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t size);
esp_err_t __real_esp_partition_write_raw(const esp_partition_t *p, size_t off, const void *src, size_t size);
esp_err_t __real_esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t size);

static StaticSemaphore_t s_mutexMem;
static SemaphoreHandle_t s_mutex;
static const esp_partition_t *s_part;
static const uint8_t *s_map;

static void lock(void)
{
    if (!s_mutex) s_mutex = xSemaphoreCreateRecursiveMutexStatic(&s_mutexMem);      /* (first use: while booting, one task) */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) xSemaphoreTakeRecursive(s_mutex, portMAX_DELAY);
}

static void unlock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) xSemaphoreGiveRecursive(s_mutex);
}

esp_err_t __wrap_esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t size)
{
    if (p == NULL || p->type != ESP_PARTITION_TYPE_DATA || p->subtype != ESP_PARTITION_SUBTYPE_DATA_FAT || p->encrypted || size < 128)
        return __real_esp_partition_read(p, off, dst, size);
    lock();
    if (s_part == NULL) {
        esp_partition_mmap_handle_t h;
        const void *at;
        s_part = p;
        if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &at, &h) == ESP_OK) s_map = at;
    }
    esp_err_t e = ESP_OK;
    if (p == s_part && s_map != NULL && off <= p->size && size <= p->size - off) memcpy(dst, s_map + off, size);
    else e = __real_esp_partition_read(p, off, dst, size);
    unlock();
    return e;
}

esp_err_t __wrap_esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t size)
{
    lock();
    esp_err_t e = __real_esp_partition_write(p, off, src, size);
    unlock();
    return e;
}

esp_err_t __wrap_esp_partition_write_raw(const esp_partition_t *p, size_t off, const void *src, size_t size)
{
    lock();
    esp_err_t e = __real_esp_partition_write_raw(p, off, src, size);
    unlock();
    return e;
}

esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t size)
{
    lock();
    esp_err_t e = __real_esp_partition_erase_range(p, off, size);
    unlock();
    return e;
}
