
#ifndef __FLINT_SAFE_REGION_H
#define __FLINT_SAFE_REGION_H

/* Garbage collection is stop-the-world. A Java thread is either RUNNING (it may touch objects; it
 * notices a collection request at backward branches and calls) or in a SAFE region (blocked, or not
 * started yet): the collector does not wait for threads that are SAFE, and a thread cannot leave a
 * SAFE region while a collection is running.
 *
 * Put a SafeRegion around anything that may block for long, or that may wait for something another
 * Java thread has to do. Inside it, native code may only use objects that are reachable from
 * the Java stack (its arguments are) or freshly created (still protected). Regions nest. Threads that
 * do not run Java code may use it too: it does nothing there. */
class SafeRegion {
public:
    SafeRegion(void);
    ~SafeRegion(void);
private:
    class FExec *exec;
    SafeRegion(const SafeRegion &) = delete;
    void operator=(const SafeRegion &) = delete;
};

#endif /* __FLINT_SAFE_REGION_H */
