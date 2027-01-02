/**
  ******************************************************************************
  * @file    runtime_config.c
  * @brief   上报周期的恢复、在线修改与延后保存
  *
  *  - 从 AT24C02 的 0x40 读取八字节记录，标识、校验和及周期范围均通过才采用。
  *  - 更新先在内存生效，网络任务统一写入；写失败后间隔五秒再尝试。
  ******************************************************************************
  */
#include "runtime_config.h"
#include "app_config.h"
#include "bsp_i2c_at24c02.h"
#include "bsp_log.h"
#include "FreeRTOS.h"
#include "task.h"

#define CONFIG_EE_ADDR 0x40u
#define CONFIG_MAGIC0  0x45u
#define CONFIG_MAGIC1  0x47u
#define CONFIG_SIZE    8u

static volatile uint32_t s_interval_ms = CLOUD_PUB_MS_DEFAULT;
static volatile uint8_t s_save_requested;

static uint8_t config_sum(const uint8_t *bytes, uint8_t length)
{
    uint8_t sum = 0x5Au;
    for (uint8_t i = 0; i < length; ++i) sum = (uint8_t)(sum + bytes[i]);
    return sum;
}

void runtime_config_init(void)
{
    uint8_t bytes[CONFIG_SIZE];
    if (at24c02_read(CONFIG_EE_ADDR, bytes, sizeof(bytes)) != AT24C02_OK) return;
    /* 兼容旧记录：忽略偏移 2 的档位字节，保留已保存的周期。 */
    if (bytes[0] != CONFIG_MAGIC0 || bytes[1] != CONFIG_MAGIC1 ||
        bytes[7] != config_sum(bytes, 7u)) return;

    /* 旧格式把秒数按低字节在前存放，读取后再换算为内部使用的毫秒。 */
    uint32_t seconds = (uint32_t)bytes[3] | ((uint32_t)bytes[4] << 8);
    if (seconds < CLOUD_PUB_MIN_S || seconds > CLOUD_PUB_MAX_S) return;
    s_interval_ms = seconds * 1000u;
    LOG_INFO("[CFG] interval=%lus\r\n", (unsigned long)seconds);
}

uint32_t runtime_config_interval_s(void)
{
    taskENTER_CRITICAL();
    uint32_t seconds = s_interval_ms / 1000u;
    taskEXIT_CRITICAL();
    return seconds;
}

void runtime_config_set_interval_s(uint32_t seconds)
{
    if (seconds < CLOUD_PUB_MIN_S) seconds = CLOUD_PUB_MIN_S;
    if (seconds > CLOUD_PUB_MAX_S) seconds = CLOUD_PUB_MAX_S;
    taskENTER_CRITICAL();
    uint32_t value = seconds * 1000u;
    if (s_interval_ms != value)
    {
        s_interval_ms = value;
        s_save_requested = 1u;
    }
    taskEXIT_CRITICAL();
}

void runtime_config_step(void)
{
    static uint8_t retry;
    static uint32_t failed_at;
    if (!s_save_requested) return;
    if (retry && xTaskGetTickCount() - failed_at < pdMS_TO_TICKS(5000u)) return;
    /* 在同一临界区取出本次待保存值并清除请求；写入期间发生的新修改仍会触发下一轮保存。 */
    taskENTER_CRITICAL();
    uint16_t seconds = (uint16_t)(s_interval_ms / 1000u);
    s_save_requested = 0u;
    taskEXIT_CRITICAL();

    uint8_t bytes[CONFIG_SIZE] = {
        CONFIG_MAGIC0, CONFIG_MAGIC1, 0u,
        (uint8_t)seconds, (uint8_t)(seconds >> 8), 0u, 0u, 0u
    };
    bytes[7] = config_sum(bytes, 7u);
    retry = at24c02_write(CONFIG_EE_ADDR, bytes, sizeof(bytes)) != AT24C02_OK;
    if (retry)
    {
        failed_at = xTaskGetTickCount();
        taskENTER_CRITICAL();
        s_save_requested = 1u;
        taskEXIT_CRITICAL();
        LOG_WARN("[CFG] EEPROM write failed\r\n");
    }
}
