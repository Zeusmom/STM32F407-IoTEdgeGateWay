/**
  ******************************************************************************
  * @file    network_task.c
  * @brief   以太网协议栈和上层业务的统一轮询入口
  *
  *  - 网络任务独占 lwIP 原始接口，依次处理链路、消息、授时、命令、遥测和诊断。
  *  - 升级下载期间复用轮询函数保持收发和任务签到，只有外层循环会启动下载。
  ******************************************************************************
  */
#include "app_health.h"
#include "app_probe.h"
#include "network_task.h"
#include "command.h"
#include "app_config.h"
#include "app_ota.h"
#include "app_offline.h"
#include "telemetry.h"
#include "eth_mqtt.h"
#include "eth_sntp.h"
#include "network_diag.h"
#include "runtime_config.h"
#include "bsp_log.h"
#include "FreeRTOS.h"
#include "task.h"
#include "lwip.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

extern struct netif gnetif;
extern volatile uint32_t g_eth_tx_err;
extern volatile uint32_t g_eth_last_st;
extern volatile uint32_t g_eth_errcode;

void network_poll(void)
{
    static uint8_t previous_link = 0xFFu;
    static uint32_t previous_errors;

    /* 先处理网卡收包和协议超时，使后续状态机能看到本轮回调更新的结果。 */
    MX_LWIP_Process();
    uint8_t link_up = (uint8_t)(netif_is_link_up(&gnetif) != 0);
    eth_mqtt_step(link_up, telemetry_has_timed_out(xTaskGetTickCount()));
    uint8_t online = (uint8_t)(eth_mqtt_state() == ETH_MQTT_ONLINE);
    int sync_result = eth_sntp_step(link_up);
    command_step(online);
    runtime_config_step();
    telemetry_step(xTaskGetTickCount(), online);
    network_diag_step(xTaskGetTickCount(), online, sync_result);

    if (link_up != previous_link)
    {
        previous_link = link_up;
        LOG_INFO("[NET] link %s ip=%s\r\n", link_up ? "UP" : "DOWN",
                   ip4addr_ntoa(netif_ip4_addr(&gnetif)));
    }
    if (g_eth_tx_err != previous_errors)
    {
        previous_errors = g_eth_tx_err;
        LOG_WARN("[NET] tx fail #%lu st=%lu ec=%lu\r\n",
                   (unsigned long)g_eth_tx_err, (unsigned long)g_eth_last_st,
                   (unsigned long)g_eth_errcode);
    }
    probe_inc(PROBE_NETWORK);
    app_health_beat(APP_HEALTH_NETWORK);
}

void vNetworkTask(void *argument)
{
    (void)argument;
    app_ota_boot_init();
    offline_cache_init();
    LOG_WARN("[CACHE] eth pending=%lu\r\n", (unsigned long)offline_cache_count());

    MX_LWIP_Init();
    LOG_INFO("[NET] eth up %s -> broker %s:%u topic \"%s\"\r\n",
               NET_LOCAL_IP, EDGE_MQTT_HOST, (unsigned)EDGE_MQTT_PORT,
               EDGE_MQTT_TOPIC);

    for (;;)
    {
        network_poll();

        /* 下载过程还会调用网络轮询，只有外层任务循环可以取走升级请求，防止重复进入下载。 */
        if (app_ota_pending())
        {
            LOG_INFO("[OTA] begin\r\n");
            (void)app_ota_run();
        }

        vTaskDelay(pdMS_TO_TICKS(2u));
    }
}
