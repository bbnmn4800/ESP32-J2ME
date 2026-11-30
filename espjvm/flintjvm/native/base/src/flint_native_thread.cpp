
#include "flint.h"
#include "flint_java_thread.h"
#include "flint_system_api.h"
#include "flint_native_thread.h"

jvoid NativeThread_Start0(FNIEnv *env, jthread thread) {
    static constexpr ConstNameAndType runName("run", "()V");
    Flint *flint = ((FExec *)env)->getFlint();
    jobject task = thread->getTask();
    FExec *exec = flint->newExecution(((FExec *)env), thread);
    if(exec == NULL) return;
    if(task == 0) task = thread;

    /* run() may be inherited (e.g. an abstract Canvas base class implementing Runnable, very
     * common in J2ME games): search the whole class hierarchy, not just the task's own class. */
    jmethodId method = flint->findMethod((FExec *)env, task->type, (ConstNameAndType *)&runName);
    if(method == NULL) {
        flint->freeExecution(exec);
        if(!((FExec *)env)->hasException())
            env->throwNew(env->findClass("java/lang/NoSuchMethodError"), "%s.%s", task->getTypeName(), "run()");
        return;
    }

    if(!exec->run(method, 1, task)) {
        flint->freeExecution(exec);
        env->throwNew(env->findClass("java/lang/Exception"), "Thread start failed");
    }
}

jvoid NativeThread_Yield0(FNIEnv *env) {
    (void)env;
    FlintAPI::Thread::yield();
}

jvoid NativeThread_SetPriority0(FNIEnv *env, jthread thread, jint newPriority) {
    /* Thread priority is advisory. We don't remap it onto the FreeRTOS scheduler
     * (risk of starving the VM/render threads), so ignore it. Must NOT throw:
     * J2ME code commonly does setPriority() immediately before start(), and
     * throwing here prevents the thread from ever starting. */
    (void)env;
    (void)thread;
    (void)newPriority;
}

jvoid NativeThread_Interrupt0(FNIEnv *env, jthread thread) {
    /* under the VM lock: a finishing thread clears its handle there before its task is deleted */
    Flint *flint = ((FExec *)env)->getFlint();
    flint->lock();
    FlintAPI::Thread::ThreadHandle handle = thread->getHandle();
    if(handle != NULL) FlintAPI::Thread::notify(handle, (uint32_t)handle);
    flint->unlock();
}

jint NativeThread_ActiveCount(FNIEnv *env) {
    return ((FExec *)env)->getFlint()->threadCount();
}

jthread NativeThread_CurrentThread(FNIEnv *env) {
    return ((FExec *)env)->getOwnerThread();
}

jvoid NativeThread_Sleep0(FNIEnv *env, jlong millis) {
    int64_t startTime = FlintAPI::System::getTimeMillis();
    jthread ownerThread = ((FExec *)env)->getOwnerThread();
    while((int64_t)(FlintAPI::System::getTimeMillis() - startTime) < millis) {
        int64_t remaining = millis - (FlintAPI::System::getTimeMillis() - startTime);
        if(remaining > 1000) remaining = 1000;
        /* <= 0, not < 0: the clock can tick between the loop check and this line, and
         * FlintAPI::Thread::wait(0) means "wait FOREVER" — a sleep(1) then never returned
         * (froze Asphalt 4, whose frame loop sleeps 1 ms whenever a frame runs late). */
        else if(remaining <= 0) return;
        if(env->hasTerminateRequest()) return;
        if(ownerThread->getInterrupt()) {
            env->throwNew(env->findClass("java/lang/InterruptedException"), "sleep interrupted");
            ownerThread->clearInterrupt();
            return;
        }
        FlintAPI::Thread::wait((uint32_t)remaining);
    }
}
