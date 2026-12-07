/**
  ******************************************************************************
  * @file    app_udp.c
  * @brief   UDP 上行通道实现（StepE）
  *
  *  职责：
  *  1. NO_SYS=1 模式下周期调 MX_LWIP_Process()（收帧/超时/链路检查）
  *  2. 从 xQueueSensor 取 sensor_msg_t -> app_pack JSON -> udp_sendto 电脑
  *
  *  设计约束：
  *  - LwIP raw API 单任务访问（本任务），与 FreeRTOS 队列天然解耦
  *  - 首包可能失败/延迟：对端 IP 的 ARP 需先解析一次（正常现象）
  *  - 日志降噪：成功每 10 条打 1 条，错误立即打
  * ******************************************************************************
  */
#include "app_udp.h"
#include "app_msg.h"
#include "app_pack.h"
#include "lwip.h"
#include "lwip/udp.h"
#include "bsp_uart.h"
#include "queue.h"
#include <string.h>

/* gnetif 定义在 LWIP/App/lwip.c（lwip.h/ethernetif.h 均未导出声明） */
extern struct netif gnetif;

/* 上行目标：电脑网卡（直连网线，PC 手动配 192.168.0.1）+ 调试助手监听端口 */
#define APP_UDP_DEST_IP     "192.168.0.1"
#define APP_UDP_DEST_PORT   8080u

/* 发送周期：与传感器 2s 采样对齐（队列无数据时只跑 LwIP 轮询） */
#define NET_POLL_MS         10u

void vNetTask(void *pvParameters)
{
    QueueHandle_t q = (QueueHandle_t)app_sensor_queue();
    static char json[APP_PACK_JSON_SIZE];   /* 静态缓冲，不占任务栈 */

    /* 等协议栈就绪（MX_LWIP_Init 在 main 调度器启动前已跑完） */
    while (!netif_is_up(&gnetif))
    {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    log_printf("[UDP] netif up: %s:%u\r\n", ip4addr_ntoa(netif_ip4_addr(&gnetif)),
               (unsigned)APP_UDP_DEST_PORT);

    /* 目标地址/端口 */
    ip4_addr_t dst_ip;
    IP4_ADDR(&dst_ip, 192, 168, 0, 1);

    struct udp_pcb *pcb = udp_new();
    if (pcb == NULL)
    {
        log_printf("[UDP] pcb create FAILED\r\n");
        vTaskDelete(NULL);
    }

    sensor_msg_t  msg;
    uint32_t sent_ok = 0, sent_err = 0;

    for (;;)
    {
        /* LwIP 周期服务：收帧 + 超时 + 链路检查（10ms 节拍） */
        MX_LWIP_Process();

        /* 非阻塞收采样数据（一次排空只留最新） */
        uint8_t has_new = 0;
        while (xQueueReceive(q, &msg, 0) == pdTRUE)
        {
            has_new = 1;
        }

        if (has_new)
        {
            int len = app_pack_sensor_json(&msg, json, sizeof(json));
            if (len > 0)
            {
                struct pbuf *pb = pbuf_alloc(PBUF_TRANSPORT, (u16_t)len, PBUF_RAM);
                if (pb != NULL)
                {
                    memcpy(pb->payload, json, (size_t)len);
                    if (udp_sendto(pcb, pb, &dst_ip, APP_UDP_DEST_PORT) == ERR_OK)
                    {
                        sent_ok++;
                        if ((sent_ok % 10u) == 1u)
                        {
                            log_printf("[UDP] sent #%lu: %s\r\n",
                                       (unsigned long)sent_ok, json);
                        }
                    }
                    else
                    {
                        sent_err++;
                        /* ARP 未解析/链路断等，立即报（首包失败属正常） */
                        log_printf("[UDP] send failed (#%lu err, #%lu ok)\r\n",
                                   (unsigned long)sent_err, (unsigned long)sent_ok);
                    }
                    pbuf_free(pb);
                }
                else
                {
                    log_printf("[UDP] pbuf alloc FAILED\r\n");
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(NET_POLL_MS));
    }
}
