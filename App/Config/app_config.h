/**
  ******************************************************************************
  * @file    app_config.h
  * @brief   应用层通道与上云参数集中配置
  *
  *  APP_NET_ETH:
  *    1 = 以太网 LwIP（StepE/15b，需 B1=ON 且 CubeMX 使能 ETH+LwIP）
  *    0 = ESP8266 WiFi（当前方案，USART6 PC6/PC7）
  *  两个通道在硬件上互斥（PA1 二选一），代码用该宏整体切换。
  ******************************************************************************
  */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* ============================ 上行通道选择 ================================ */
#ifndef APP_NET_ETH
#define APP_NET_ETH   0
#endif

/* WiFi / broker 私有配置（不入库，见 App/Config/app_secrets.h） */
#include "app_secrets.h"

/* ============================ MQTT 业务参数 ============================== */
/* 巴法云：clientId=私钥(UID)，用户名/密码留空；私有值在 app_secrets.h */
#ifndef BEMFA_UID
#define BEMFA_UID             "YOUR_BEMFA_UID"
#endif
#ifndef BEMFA_TOPIC
#define BEMFA_TOPIC           "edgegw"
#endif

#define CLOUD_CLIENT_ID       BEMFA_UID
#define CLOUD_KEEPALIVE_S     30u
/* 巴法云只路由控制台创建的基础主题：发到 "主题/up" 的消息不会投递给任何订阅者
 * （2026-12-17 实测，连订阅 "主题/up" 的客户端也收不到），故上下行统一用基础主题。
 * 本地 mosquitto 两种路径都支持，Python 侧同时订阅两处，互不影响。 */
#define CLOUD_TOPIC_POST      BEMFA_TOPIC            /* 上行 */
#define CLOUD_TOPIC_SET       BEMFA_TOPIC            /* 下行：订阅基础主题 */
#define CLOUD_RECONNECT_MS    5000u                  /* 断线退避 */

/* NTP 授时（WiFi 连上后、开 MQTT TCP 前，临时 UDP 连接查询一次） */
#define NTP_SERVER            "ntp.aliyun.com"
#define NTP_PORT              123u
#define CLOUD_PING_MS         20000u                 /* 心跳周期（keepalive 30s） */
#define CLOUD_PUB_MS          10000u                 /* 上报节流：免费版约 10 条/分钟 */

/* ======================= RS485 温湿度变送器（KTH2-R） ====================== */
/* 板载 MAX485(U7) 经 P15 跳线(1-2/3-4) 接 USART2：PA2=TX / PA3=RX / PG6=RE。
 * 变送器出厂值：地址 1、9600 8N1；寄存器映射见 bsp_rs485.h。 */
#define RS485_ADDR            1u                     /* 从站地址（0x000C 可改） */
#define RS485_BAUD            9600u                  /* 波特率（0x000D 可改） */
#define RS485_TIMEOUT_MS      200u                   /* 单次应答超时 */
#define RS485_RETRY           1u                     /* 失败重试次数（0=不重试） */

#endif /* APP_CONFIG_H */
