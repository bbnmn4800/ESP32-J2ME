
#include "flint_mutex.h"
#include "flint_system_api.h"
#include "flint_safe_region.h"

FMutex::FMutex(void) : owner(NULL), nest(0) {

}

/* The address of a thread-local variable identifies the thread (asking FreeRTOS is far slower). */
static thread_local char threadMark;

void FMutex::lock(void) {
    void *self = &threadMark;
    if(owner.load(memory_order_relaxed) == self) { nest++; return; }
    /* (Thread::yield is a safe region: a thread waiting for the lock never delays the collector,
     * which holds it.) */
    while(1) {
        void *none = NULL;
        if(owner.load(memory_order_relaxed) == NULL && owner.compare_exchange_weak(none, self, memory_order_acquire)) break;
        FlintAPI::Thread::yield();
    }
    nest = 1;
}

void FMutex::unlock(void) {
    if(owner.load(memory_order_relaxed) == (void *)&threadMark && --nest == 0) owner.store(NULL, memory_order_release);
}
