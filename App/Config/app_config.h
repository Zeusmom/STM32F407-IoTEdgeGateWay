/**
  ******************************************************************************
  * @file    app_config.h
  * @brief   固件版本、以太网参数和传感器编译选项
  *
  *  - 本机地址、网关、授时服务器和上报周期范围在此集中定义。
  *  - 外接温湿度与光照设备共用 USART6，两个从站地址必须不同。
  *  - 服务器账号由本地配置提供，示例文件仅用于说明所需字段。
  ******************************************************************************
  */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* 以太网直连 RK3568，B1 拨到开以接通 RMII 参考时钟。 */
#include "app_secrets.h"

#define APP_FW_VERSION "v0.21"

/* 仿真构建可通过编译参数切换，默认采集真实传感器。 */
#ifndef SENSOR_SIMULATE
#define SENSOR_SIMULATE 0
#endif

#define NET_LOCAL_IP      "192.168.10.2"
#define NET_GATEWAY_IP    "192.168.10.1"
#define NET_NETMASK       "255.255.255.0"

#define CLOUD_KEEPALIVE_S     30u
#define CLOUD_PUB_MS_DEFAULT  2000u
#define CLOUD_PUB_MIN_S       1u
#define CLOUD_PUB_MAX_S       300u
#ifndef EDGE_MQTT_DIAG_TOPIC
#define EDGE_MQTT_DIAG_TOPIC "edge/diag"
#endif
#ifndef EDGE_MQTT_ACK_TOPIC
#define EDGE_MQTT_ACK_TOPIC  "edge/ack"
#endif

/* 未启用域名解析，授时服务器使用固定 IPv4 地址。 */
#define NTP_PORT  123u
#define NTP_IP_1  NET_GATEWAY_IP
#define NTP_IP_2  "203.107.6.88"
#define NTP_IP_3  "120.25.115.20"

/* USART6 9600 8N1；B-RS-L30 须单独改址后再与 KTH2-R 并联。 */
#define SENSOR_EN_RS485   1
#define RS485_TH_ADDR     1u
#define RS485_LUX_ADDR    2u
#define RS485_TIMEOUT_MS  150u
#if RS485_TH_ADDR == RS485_LUX_ADDR || RS485_TH_ADDR < 1 || RS485_TH_ADDR > 254 || \
    RS485_LUX_ADDR < 1 || RS485_LUX_ADDR > 254
#error "RS485 sensors require distinct addresses in 1..254"
#endif

#endif /* APP_CONFIG_H */
