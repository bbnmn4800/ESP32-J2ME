
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "flint_system_api.h"
#include "flint_safe_region.h"

using namespace FlintAPI::Thread;

ThreadHandle FlintAPI::Thread::create(void (*task)(void *), void *param, uint32_t stackSize) {
    TaskHandle_t xHandle = NULL;
    /* The C++ interpreter + native methods run on this native stack. The stock 5KB overflows
     * (silent freeze) on a real game's deep call chains, but a big stack won't fit in the
     * ~512KB internal RAM. So allocate the stack in PSRAM (8MB) via xTaskCreateWithCaps
     * (enabled by CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY); the TCB stays internal. */
    uint32_t nativeStack = (stackSize > 98304) ? stackSize : 98304;   /* 96KB in PSRAM */
    /* All Java threads share one core. J2ME games were written for (and tested on) single-core phones, and
     * many have races that only show when two threads really run at the same time: a constructor that
     * starts a thread and then goes on initializing the object, for example. (The other core has
     * the display, sound and touch tasks.) */
    if(xTaskCreatePinnedToCoreWithCaps(task, "FlintJavaThread", nativeStack, param, tskIDLE_PRIORITY + 1, &xHandle, 0, MALLOC_CAP_SPIRAM) != pdPASS)
        return NULL;
    return (void *)xHandle;
}

ThreadHandle FlintAPI::Thread::getCurrentThread(void) {
    return (void *)xTaskGetCurrentTaskHandle();
}

void FlintAPI::Thread::terminate(ThreadHandle handle) {
    vTaskDeleteWithCaps((TaskHandle_t)handle);
}

void FlintAPI::Thread::sleep(uint32_t ms) {
    SafeRegion safe;
    TickType_t tick = pdMS_TO_TICKS(ms);
    vTaskDelay((tick < 1) ? 1 : tick);
}

void FlintAPI::Thread::yield(void) {
    SafeRegion safe;
    vTaskDelay(1);
}

void FlintAPI::Thread::pause(void) {
    vTaskDelay(1);
}

bool FlintAPI::Thread::wait(uint32_t ms, uint32_t *notifyValue) {
    SafeRegion safe;
    if(ms > 0)
        return xTaskNotifyWait(0, ULONG_MAX, notifyValue, pdMS_TO_TICKS(ms));
    else
        return xTaskNotifyWait(0, ULONG_MAX, notifyValue, portMAX_DELAY);
}

bool FlintAPI::Thread::isRunnable(ThreadHandle handle) {
    eTaskState st = eTaskGetState((TaskHandle_t)handle);
    return st == eRunning || st == eReady;
}

void FlintAPI::Thread::notify(ThreadHandle handle, uint32_t notifyValue) {
    xTaskNotify((TaskHandle_t)handle, notifyValue, eSetValueWithOverwrite);
}
