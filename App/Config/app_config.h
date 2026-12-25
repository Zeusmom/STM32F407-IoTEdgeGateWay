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
/* 1 = 以太网 LwIP（STM32 网口 <-> RK3568 网口A，静态 192.168.10.2）
 * 0 = ESP8266 WiFi（USART6 PC6/PC7，巴法云 / 局域网 AP）
 * 注意：网口启用后 PA2(MDIO)/PC4(RXD0) 被占用，RS485(USART2) 与 GUVA(ADC1_IN14)
 *       必须让位——当前工程已移除 GUVA，RS485 待迁到 UART4 后再启用。 */
#ifndef APP_NET_ETH
#define APP_NET_ETH   1
#endif

/* 历史 StepE 的 UDP 直发通道（app_udp.c），已被 MQTT 取代，保留源码仅供查阅 */
#define APP_NET_UDP   0

/* 以太网静态地址（与 RK3568 网口A 同网段，点对点，无需 NAT） */
#define NET_LOCAL_IP      "192.168.10.2"
#define NET_GATEWAY_IP    "192.168.10.1"
#define NET_NETMASK       "255.255.255.0"

/* WiFi / broker 私有配置（不入库，见 App/Config/app_secrets.h） */
#include "app_secrets.h"

/* ============================ MQTT 业务参数 ============================== */
/* 两档服务器地址 / clientId / 主题都在 app_secrets.h：
 *   档位 0 = EDGE_*  （K1 MINI 局域网 mosquitto）
 *   档位 1 = CLOUD_* （巴法云）
 * 运行时由 GUI 云端页选择，选择结果存 AT24C02，掉电不丢。 */
#define CLOUD_PROFILE_DEFAULT 0u          /* 0=K1 MINI 边缘网关，1=巴法云 */
#define CLOUD_PROFILE_COUNT   2u

#define CLOUD_KEEPALIVE_S     30u
#define APP_FW_VERSION "v0.10"
#ifndef EDGE_MQTT_DIAG_TOPIC
#define EDGE_MQTT_DIAG_TOPIC "edge/diag"
#endif
#ifndef EDGE_MQTT_ACK_TOPIC
#define EDGE_MQTT_ACK_TOPIC   "edge/ack"
#endif
/* 巴法云只路由控制台创建的基础主题：发到 "主题/up" 的消息不会投递给任何订阅者
 * （2026-12-17 实测，连订阅 "主题/up" 的客户端也收不到），故上下行统一用基础主题。
 * 本地 mosquitto 两种路径都支持，Python 侧同时订阅两处，互不影响。 */
#define CLOUD_RECONNECT_MS    5000u                  /* 断线退避 */

/* NTP 授时（WiFi 连上后、开 MQTT TCP 前，临时 UDP 连接查询一次） */
#define NTP_SERVER            "ntp.aliyun.com"
#define NTP_PORT              123u
/* 网口版 SNTP：本工程没开 DNS，直接写 IPv4，按顺序尝试。
 * 首选用 RK3568 自带的 ntpd（已与公网同步），这样不依赖 RK 开 IP 转发/NAT；
 * 后两个公网地址只在 RK 配了 NAT 出网时才有用。 */
#define NTP_IP_1              NET_GATEWAY_IP        /* RK3568 ntpd 192.168.10.1 */
#define NTP_IP_2              "203.107.6.88"        /* ntp.aliyun.com */
#define NTP_IP_3              "120.25.115.20"       /* ntp1.aliyun.com */
#define CLOUD_PING_MS         20000u                 /* 心跳周期（keepalive 30s） */
#define CLOUD_PUB_MS_DEFAULT  2000u                  /* 默认上报周期 2s（1~300s，GUI 可调） */
#define CLOUD_PUB_MIN_S       1u                     /* 周期下限（秒） */
#define CLOUD_PUB_MAX_S       300u                   /* 周期上限（秒） */

/* ======================= RS485 温湿度变送器（KTH2-R） ====================== */
/* 板载 MAX485(U7) 经 P15 跳线(1-2/3-4) 接 USART2：PA2=TX / PA3=RX / PG6=RE。
 * 变送器出厂值：地址 1、9600 8N1；寄存器映射见 bsp_rs485.h。 */
#define RS485_ADDR            1u                     /* 从站地址（0x000C 可改） */
#define RS485_BAUD            9600u                  /* 波特率（0x000D 可改） */
#define RS485_TIMEOUT_MS      200u                   /* 单次应答超时 */
#define RS485_RETRY           1u                     /* 失败重试次数（0=不重试） */

#endif /* APP_CONFIG_H */
