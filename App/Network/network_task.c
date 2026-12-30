/**
 * Ethernet network-task owner. No other task calls lwIP raw APIs.
 */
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
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "lwip.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

extern struct netif gnetif;
extern void probe_inc(uint32_t index);
extern volatile uint32_t g_eth_tx_err;
extern volatile uint32_t g_eth_last_st;
extern volatile uint32_t g_eth_errcode;

void network_poll(void)
{
    static uint8_t previous_link = 0xFFu;
    static uint32_t previous_errors;

    probe_inc(9u);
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
        log_printf("[NET] link %s ip=%s\r\n", link_up ? "UP" : "DOWN",
                   ip4addr_ntoa(netif_ip4_addr(&gnetif)));
    }
    if (g_eth_tx_err != previous_errors)
    {
        previous_errors = g_eth_tx_err;
        log_printf("[NET] tx fail #%lu st=%lu ec=%lu\r\n",
                   (unsigned long)g_eth_tx_err, (unsigned long)g_eth_last_st,
                   (unsigned long)g_eth_errcode);
    }
}

void vNetworkTask(void *argument)
{
    (void)argument;
    app_ota_boot_init();
    offline_cache_init();
    log_printf("[CACHE] eth pending=%lu\r\n", (unsigned long)offline_cache_count());

    MX_LWIP_Init();
    log_printf("[NET] eth up %s -> broker %s:%u topic \"%s\"\r\n",
               NET_LOCAL_IP, EDGE_MQTT_HOST, (unsigned)EDGE_MQTT_PORT,
               EDGE_MQTT_TOPIC);

    for (;;)
    {
        network_poll();

        if (app_ota_pending())
        {
            log_printf("[OTA] begin\r\n");
            (void)app_ota_run();
        }

        vTaskDelay(pdMS_TO_TICKS(2u));
    }
}
