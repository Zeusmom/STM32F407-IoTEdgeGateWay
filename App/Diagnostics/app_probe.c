/**
  ******************************************************************************
  * @file    app_probe.c
  * @brief   借助实时时钟备份寄存器记录复位前的任务进度
  *
  *  - 每个任务使用独立计数，另用阶段号定位采集任务停在了哪一步。
  *  - 启用后在启动阶段先打印上一轮记录，再清零供本次运行使用。
  ******************************************************************************
  */
#include "app_probe.h"
#include "main.h"
#include "bsp_log.h"

#if PROBE_ENABLE
static volatile uint32_t *probe_reg(uint32_t idx)
{
    /* 第一个备份寄存器距外设基址 0x50 字节，后续寄存器按四字节连续排列。 */
    return (volatile uint32_t *)(RTC_BASE + 0x50u + (idx * 4u));
}

void probe_inc(uint32_t idx)
{
    *probe_reg(idx) = (*probe_reg(idx) + 1u) & 0xFFFFFu;
}

void probe_set(uint32_t idx, uint32_t v)
{
    *probe_reg(idx) = v & 0xFFFFFu;
}

void probe_report(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    LOG_INFO("[PROBE] sensor=%lu cloud=%lu gui=%lu key=%lu wdg=%lu stage=%lu\r\n",
               (unsigned long)*probe_reg(PROBE_SENSOR),
               (unsigned long)*probe_reg(PROBE_NETWORK),
               (unsigned long)*probe_reg(PROBE_GUI),
               (unsigned long)*probe_reg(PROBE_KEY),
               (unsigned long)*probe_reg(PROBE_WDG),
               (unsigned long)*probe_reg(PROBE_STAGE));
    for (uint32_t i = PROBE_SENSOR; i <= PROBE_STAGE; i++)
    {
        probe_set(i, 0u);
    }
}
#endif
