
#ifndef __FLINT_MUTEX_H
#define __FLINT_MUTEX_H

#include <atomic>
#include "flint_std.h"

using namespace std;

class FMutex {
private:
    atomic<void *> owner;
    uint32_t nest;              /* touched by the owner only */

    FMutex(const FMutex &) = delete;
    void operator=(const FMutex &) = delete;
public:
    FMutex(void);

    void lock(void);
    void unlock(void);
};

#endif /* __FLINT_MUTEX_H */
