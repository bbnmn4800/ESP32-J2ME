
#ifndef __FLINT_HEAP_H
#define __FLINT_HEAP_H

#include "flint_std.h"

class JObject;

/* The object heap: pages of equal cells, one kind of page per cell size and per "may hold references"
 * (the collector never looks inside the others). Mark bits are kept outside the objects and simply
 * become the allocation bits after a collection, so nothing is swept and dead objects are never
 * touched again. A thread allocates by bumping a pointer through a run of free cells in a page that
 * only it uses; that needs no lock and a few instructions (compiled code does it inline). Objects
 * bigger than MAX_SMALL are separate blocks, found through a hash table. */
class ObjHeap {
public:
    static constexpr uint32_t PAGE_SHIFT = 13, PAGE_SIZE = 1u << PAGE_SHIFT;
    static constexpr uint32_t CHUNK_SHIFT = 17, CHUNK_SIZE = 1u << CHUNK_SHIFT, CHUNK_PAGES = CHUNK_SIZE / PAGE_SIZE;
    static constexpr uint32_t CLASSES = 22, KINDS = 2 * CLASSES, KIND_PERM = KINDS;
    static constexpr uint32_t MAX_SMALL = 2048;
    static constexpr uint32_t BITS = PAGE_SIZE / 16 / 32;

    struct Page {
        uint8_t *base;
        uint32_t recip;             /* 2^20 / cell size, rounded up */
        uint16_t cellSize;          /* 0: not in use */
        uint16_t cells;
        uint16_t freeIndex;         /* cells below it are in use, cells above it if their bit is set */
        uint8_t kind;
        bool scan;                  /* objects in it may hold references */
        Page *next;                 /* in a list of pages with free cells / of unused pages */
        uint32_t alloc[BITS];
        uint32_t mark[BITS];

        uint32_t indexOf(const void *p) const { return (((uint32_t)p & (PAGE_SIZE - 1)) * recip) >> 20; }
    };

    /* What one thread allocates from. */
    struct Run { uint8_t *cur, *end; };
    struct Cache {
        Run run[KINDS];
        Page *page[KINDS];
    };

    ObjHeap(void);

    static uint32_t kindOf(uint32_t size, bool scan) { return sizeClass[(size + 7) >> 3] + (scan ? CLASSES : 0); }
    static uint32_t cellOf(uint32_t kind) { return cellSizes[kind % CLASSES]; }

    /* Make `cache` ready for at least one more allocation of this kind, from its own page. */
    static bool nextRun(Cache *cache, uint32_t kind, bool single);
    bool newPage(Cache *cache, uint32_t kind);              /* VM lock held. False: out of memory */
    void release(Cache *cache);                             /* VM lock held. The thread is gone */
    void *newPermanent(uint32_t size);                      /* VM lock held. Never collected, never scanned */
    void *newLarge(uint32_t size, bool scan, bool fast);    /* VM lock held */

    /* --- collector (the world is stopped) --- */
    void stop(Cache *cache);                                /* before marking, for every cache */
    /* Mark an object. True: it was not marked before and may hold references. */
    bool mark(JObject *obj) {
        Page *p = pageOf(obj);
        if(p != NULL) {
            uint32_t i = p->indexOf(obj), bit = 1u << (i & 31);
            if(p->mark[i >> 5] & bit) return false;
            p->mark[i >> 5] |= bit;
            return p->scan;
        }
        Large *l = largeOf(obj);
        if(l->marked) return false;
        l->marked = 1;
        return l->scan != 0;
    }
    bool isMarked(JObject *obj) const {
        Page *p = pageOf(obj);
        if(p != NULL) { uint32_t i = p->indexOf(obj); return (p->mark[i >> 5] >> (i & 31)) & 1; }
        return largeOf(obj)->marked != 0;
    }
    /* Calls fn for every marked object that may hold references. */
    template<typename Func> void forEachMarked(Func fn) {
        for(Chunk *c = chunks; c != NULL; c = c->next) {
            for(uint32_t k = 0; k < CHUNK_PAGES; k++) {
                Page *p = &c->pages[k];
                if(p->cellSize == 0 || !p->scan) continue;
                for(uint32_t i = 0; i < p->cells; i++)
                    if((p->mark[i >> 5] >> (i & 31)) & 1) fn((JObject *)(p->base + i * p->cellSize));
            }
        }
        for(uint32_t i = 0; i < largeCount; i++)
            if(largeOf(largeList[i])->marked && largeOf(largeList[i])->scan) fn(largeList[i]);
    }
    JObject *lookup(uint32_t word) const;                   /* any value: the object at that address, or NULL */
    void sweep(bool poison);                                /* poison: overwrite the dead objects (test mode) */

    void freeAll(void);

    uint32_t smallSince, largeSince;        /* bytes handed out since the last collection */
    uint32_t liveSmall, liveLarge;          /* bytes that survived it */
    uint32_t freeBytes(void) const;         /* free memory inside the heap's own chunks (estimate) */
private:
    struct Chunk { Chunk *next; uint8_t *base; Page pages[CHUNK_PAGES]; };
    struct Large { uint8_t marked, scan, spare[2]; uint32_t size; uint32_t pad[2]; };
    static constexpr uint32_t MAP = 512;
    static constexpr uint32_t KEEP_PAGES = 2 * CHUNK_PAGES;

    Chunk *chunks;
    uint32_t mapBase;
    Chunk *map[MAP];                        /* by address, CHUNK_SIZE steps */
    Page *partial[KINDS];                   /* pages with free cells that no thread uses */
    Page *unused;
    uint32_t unusedCount, chunkCount;
    uint8_t *permCur, *permEnd;
    Page *permPage;
    JObject **largeList;                    /* the separate blocks, and a hash table of them */
    JObject **largeTab;
    uint32_t largeCap, largeCount;

    static const uint16_t cellSizes[CLASSES];
    static uint8_t sizeClass[MAX_SMALL / 8 + 1];

    Page *pageOf(const void *p) const {
        uint32_t i = ((uint32_t)p >> CHUNK_SHIFT) - mapBase;
        if(i >= MAP) return NULL;
        Chunk *c = map[i];
        return (c != NULL) ? &c->pages[((uint32_t)p >> PAGE_SHIFT) & (CHUNK_PAGES - 1)] : NULL;
    }
    static Large *largeOf(const JObject *obj) { return (Large *)((uint8_t *)obj - sizeof(Large)); }
    uint32_t largeSlot(const void *p) const { return (((uint32_t)p >> 3) * 2654435761u) & (largeCap - 1); }
    bool largeReserve(void);
    void largeHash(JObject *obj);
    void largeAdd(JObject *obj) { largeList[largeCount++] = obj; largeHash(obj); }
    bool newChunk(void);
    void setupPage(Page *p, uint32_t kind, uint32_t cell, bool scan);

    ObjHeap(const ObjHeap &) = delete;
    void operator=(const ObjHeap &) = delete;
};

#endif /* __FLINT_HEAP_H */
