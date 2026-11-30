
#include <string.h>
#include "flint_heap.h"
#include "flint_system_api.h"

const uint16_t ObjHeap::cellSizes[CLASSES] = {
    16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 512, 680, 1024, 1360, 2048,
};
uint8_t ObjHeap::sizeClass[MAX_SMALL / 8 + 1];

ObjHeap::ObjHeap(void) : smallSince(0), largeSince(0), liveSmall(0), liveLarge(0), chunks(NULL), mapBase(0), unused(NULL),
unusedCount(0), chunkCount(0), permCur(NULL), permEnd(NULL), permPage(NULL), largeList(NULL), largeTab(NULL), largeCap(0), largeCount(0) {
    uint32_t c = 0;
    for(uint32_t i = 0; i <= MAX_SMALL / 8; i++) {
        while(cellSizes[c] < i * 8) c++;
        sizeClass[i] = (uint8_t)c;
    }
    memset(map, 0, sizeof(map));
    memset(partial, 0, sizeof(partial));
}

bool ObjHeap::newChunk(void) {
    uint8_t *mem = (uint8_t *)FlintAPI::System::mallocPages(CHUNK_SIZE);
    if(mem == NULL) return false;
    uint32_t at = (uint32_t)mem >> CHUNK_SHIFT;
    if(chunks == NULL) mapBase = at - MAP / 2;          /* the window reaches 32 MB in both directions */
    Chunk *c = (at - mapBase < MAP) ? (Chunk *)FlintAPI::System::malloc(sizeof(Chunk)) : NULL;
    if(c == NULL) { FlintAPI::System::freePages(mem); return false; }
    memset(c, 0, sizeof(Chunk));
    c->base = mem;
    for(int32_t k = CHUNK_PAGES - 1; k >= 0; k--) {
        Page *p = &c->pages[k];
        p->base = mem + k * PAGE_SIZE;
        p->next = unused;
        unused = p;
    }
    unusedCount += CHUNK_PAGES;
    chunkCount++;
    c->next = chunks;
    chunks = c;
    map[at - mapBase] = c;
    return true;
}

void ObjHeap::setupPage(Page *p, uint32_t kind, uint32_t cell, bool scan) {
    p->kind = (uint8_t)kind;
    p->scan = scan;
    p->cellSize = (uint16_t)cell;
    p->cells = (uint16_t)(PAGE_SIZE / cell);
    p->recip = ((1u << 20) + cell - 1) / cell;
    p->freeIndex = 0;
    p->next = NULL;
    memset(p->alloc, 0, sizeof(p->alloc));
    memset(p->mark, 0, sizeof(p->mark));
}

bool ObjHeap::nextRun(Cache *cache, uint32_t kind, bool single) {
    Page *p = cache->page[kind];
    if(p == NULL) return false;
    uint32_t n = p->cells, i = p->freeIndex;
    while(i < n) {
        uint32_t w = ~p->alloc[i >> 5] >> (i & 31);
        if(w != 0) { i += __builtin_ctz(w); break; }
        i = (i | 31) + 1;
    }
    if(i >= n) {                            /* full */
        p->freeIndex = (uint16_t)n;
        cache->page[kind] = NULL;
        cache->run[kind].cur = cache->run[kind].end = NULL;
        return false;
    }
    uint32_t j = i + 1;
    while(j < n && !single) {
        uint32_t w = p->alloc[j >> 5] >> (j & 31);
        if(w != 0) { j += __builtin_ctz(w); break; }
        j = (j | 31) + 1;
    }
    if(j > n) j = n;
    p->freeIndex = (uint16_t)j;
    cache->run[kind].cur = p->base + i * p->cellSize;
    cache->run[kind].end = p->base + j * p->cellSize;
    return true;
}

bool ObjHeap::newPage(Cache *cache, uint32_t kind) {
    Page *p = partial[kind];
    if(p != NULL) {
        partial[kind] = p->next;
        p->next = NULL;
        uint32_t used = 0;
        for(uint32_t w = 0; w <= (uint32_t)(p->cells - 1) >> 5; w++) used += __builtin_popcount(p->alloc[w]);
        smallSince += (p->cells - used) * p->cellSize;
    }
    else {
        if(unused == NULL && !newChunk()) return false;
        p = unused;
        unused = p->next;
        unusedCount--;
        setupPage(p, kind, cellOf(kind), kind >= CLASSES);
        smallSince += PAGE_SIZE;
    }
    cache->page[kind] = p;
    return true;
}

void ObjHeap::stop(Cache *cache) {
    for(uint32_t k = 0; k < KINDS; k++) {
        Page *p = cache->page[k];
        /* the rest of the current run was not handed out */
        if(p != NULL && cache->run[k].cur != NULL) p->freeIndex = (uint16_t)((uint32_t)(cache->run[k].cur - p->base) / p->cellSize);
        cache->page[k] = NULL;
        cache->run[k].cur = cache->run[k].end = NULL;
    }
}

void ObjHeap::release(Cache *cache) {
    for(uint32_t k = 0; k < KINDS; k++) {
        Page *p = cache->page[k];
        if(p == NULL) continue;
        uint32_t used = (cache->run[k].cur != NULL) ? (uint32_t)(cache->run[k].cur - p->base) / p->cellSize : p->freeIndex;
        p->freeIndex = (uint16_t)used;
        if(used < p->cells) { p->next = partial[k]; partial[k] = p; }
        cache->page[k] = NULL;
        cache->run[k].cur = cache->run[k].end = NULL;
    }
}

void *ObjHeap::newPermanent(uint32_t size) {
    size = (size + 15) & ~15u;
    if(size > PAGE_SIZE / 2) {
        Large *l = largeReserve() ? (Large *)FlintAPI::System::malloc(size + sizeof(Large)) : NULL;
        if(l == NULL) return NULL;
        l->marked = 2;                      /* (stays marked) */
        l->scan = 0;
        l->size = size;
        largeAdd((JObject *)(l + 1));
        return l + 1;
    }
    if(permCur == NULL || (uint32_t)(permEnd - permCur) < size) {
        if(unused == NULL && !newChunk()) return NULL;
        Page *p = unused;
        unused = p->next;
        unusedCount--;
        setupPage(p, KIND_PERM, 16, false);
        memset(p->mark, 0xFF, sizeof(p->mark));
        permPage = p;
        permCur = p->base;
        permEnd = p->base + PAGE_SIZE;
    }
    uint8_t *ret = permCur;
    permCur += size;
    uint32_t i = permPage->indexOf(ret);
    permPage->alloc[i >> 5] |= 1u << (i & 31);
    return ret;
}

bool ObjHeap::largeReserve(void) {
    if((largeCount + 1) * 2 <= largeCap) return true;
    uint32_t cap = largeCap ? largeCap * 2 : 128;
    JObject **mem = (JObject **)FlintAPI::System::malloc((cap + cap / 2) * sizeof(JObject *));
    if(mem == NULL) return false;
    if(largeCount != 0) memcpy(mem, largeList, largeCount * sizeof(JObject *));
    if(largeList != NULL) FlintAPI::System::free(largeList);
    largeList = mem;
    largeTab = mem + cap / 2;
    largeCap = cap;
    memset(largeTab, 0, cap * sizeof(JObject *));
    for(uint32_t k = 0; k < largeCount; k++) largeHash(largeList[k]);
    return true;
}

void ObjHeap::largeHash(JObject *obj) {
    uint32_t s = largeSlot(obj);
    while(largeTab[s] != NULL) s = (s + 1) & (largeCap - 1);
    largeTab[s] = obj;
}

void *ObjHeap::newLarge(uint32_t size, bool scan, bool fast) {
    if(!largeReserve()) return NULL;
    Large *l = (Large *)(fast ? FlintAPI::System::mallocFast(size + sizeof(Large)) : FlintAPI::System::malloc(size + sizeof(Large)));
    if(l == NULL) return NULL;
    l->marked = 0;
    l->scan = scan;
    l->size = size;
    largeAdd((JObject *)(l + 1));
    largeSince += size;
    return l + 1;
}

JObject *ObjHeap::lookup(uint32_t word) const {
    if(word & 7) return NULL;
    uint32_t i = (word >> CHUNK_SHIFT) - mapBase;
    if(i < MAP && map[i] != NULL) {
        const Page *p = &map[i]->pages[(word >> PAGE_SHIFT) & (CHUNK_PAGES - 1)];
        if(p->cellSize == 0) return NULL;
        uint32_t k = p->indexOf((void *)word);
        if(k >= p->cells || p->base + k * p->cellSize != (uint8_t *)word) return NULL;
        if(k >= p->freeIndex && !((p->alloc[k >> 5] >> (k & 31)) & 1)) return NULL;
        return (JObject *)word;
    }
    if(largeCap == 0) return NULL;
    for(uint32_t s = largeSlot((void *)word); largeTab[s] != NULL; s = (s + 1) & (largeCap - 1))
        if(largeTab[s] == (JObject *)word) return (JObject *)word;
    return NULL;
}

void ObjHeap::sweep(bool poison) {
    memset(partial, 0, sizeof(partial));
    unused = NULL;
    unusedCount = 0;
    liveSmall = liveLarge = 0;

    Chunk **link = &chunks;
    for(Chunk *c = chunks; c != NULL; c = *link) {
        uint32_t inUse = 0;
        for(int32_t k = CHUNK_PAGES - 1; k >= 0; k--) {
            Page *p = &c->pages[k];
            if(p->cellSize != 0 && p->kind != KIND_PERM) {
                uint32_t live = 0;
                for(uint32_t i = 0; poison && i < p->cells; i++)
                    if(!((p->mark[i >> 5] >> (i & 31)) & 1)) memset(p->base + i * p->cellSize, 0xDB, p->cellSize);
                for(uint32_t w = 0; w <= (uint32_t)(p->cells - 1) >> 5; w++) {
                    uint32_t m = p->mark[w];
                    p->alloc[w] = m;
                    if(m != 0) { live += __builtin_popcount(m); p->mark[w] = 0; }
                }
                p->freeIndex = 0;
                liveSmall += live * p->cellSize;
                if(live == 0) p->cellSize = 0;
                else if(live < p->cells) { p->next = partial[p->kind]; partial[p->kind] = p; }
            }
            if(p->cellSize != 0) inUse++;
        }
        if(inUse == 0 && unusedCount >= KEEP_PAGES + liveSmall / PAGE_SIZE) {       /* give the chunk back */
            *link = c->next;
            map[((uint32_t)c->base >> CHUNK_SHIFT) - mapBase] = NULL;
            FlintAPI::System::freePages(c->base);
            FlintAPI::System::free(c);
            chunkCount--;
            continue;
        }
        for(int32_t k = CHUNK_PAGES - 1; k >= 0; k--) {
            Page *p = &c->pages[k];
            if(p->cellSize == 0) { p->next = unused; unused = p; unusedCount++; }
        }
        link = &c->next;
    }

    uint32_t n = 0;
    for(uint32_t k = 0; k < largeCount; k++) {
        JObject *obj = largeList[k];
        Large *l = largeOf(obj);
        if(l->marked == 0) { FlintAPI::System::free(l); continue; }
        if(l->marked == 1) l->marked = 0;
        liveLarge += l->size;
        largeList[n++] = obj;
    }
    if(n != largeCount) {
        largeCount = n;
        memset(largeTab, 0, largeCap * sizeof(JObject *));
        for(uint32_t k = 0; k < n; k++) largeHash(largeList[k]);
    }
    smallSince = largeSince = 0;
}

void ObjHeap::freeAll(void) {
    for(Chunk *c = chunks; c != NULL; ) {
        Chunk *next = c->next;
        FlintAPI::System::freePages(c->base);
        FlintAPI::System::free(c);
        c = next;
    }
    for(uint32_t k = 0; k < largeCount; k++) FlintAPI::System::free(largeOf(largeList[k]));
    if(largeList != NULL) FlintAPI::System::free(largeList);
    chunks = NULL;
    memset(map, 0, sizeof(map));
    memset(partial, 0, sizeof(partial));
    unused = NULL;
    unusedCount = chunkCount = 0;
    permCur = permEnd = NULL;
    permPage = NULL;
    largeList = largeTab = NULL;
    largeCap = largeCount = 0;
    smallSince = largeSince = liveSmall = liveLarge = 0;
}

uint32_t ObjHeap::freeBytes(void) const {
    uint32_t total = chunkCount * CHUNK_SIZE, used = liveSmall + smallSince;
    return (total > used) ? total - used : 0;
}
