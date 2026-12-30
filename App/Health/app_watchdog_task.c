#include "app_tasks.h"
#include "app_health.h"
#include "app_ota.h"
#include "app_probe.h"
#include "bsp_iwdg.h"
#include "bsp_log.h"
#include "main.h"

void vWatchdogTask(void *argument)
{
    (void)argument;
    uint32_t previous = 0u;
    for (;;)
    {
        probe_inc(PROBE_WDG);
        if (app_ota_trial_expired()) NVIC_SystemReset();

        /* 任务短暂停顿后可以自行恢复，持续超时才由独立看门狗复位。 */
        uint32_t stalled = app_health_stalled();
        if (!stalled) bsp_iwdg_refresh();
        if (stalled != previous)
        {
            LOG_ERROR("[WDG] stalled=0x%lX\r\n", (unsigned long)stalled);
            previous = stalled;
        }
        vTaskDelay(pdMS_TO_TICKS(1000u));
    }
}
