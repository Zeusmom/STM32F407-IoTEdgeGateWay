#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* 以太网直连 RK3568，B1 拨到开以接通 RMII 参考时钟。 */
#include "app_secrets.h"

#define APP_FW_VERSION "v0.17"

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

/* PA2 用于以太网管理接口，关闭板载串口 2 的收发器。 */
#define SENSOR_EN_RS485   0
#define RS485_ADDR        1u
#define RS485_BAUD        9600u
#define RS485_TIMEOUT_MS  200u
#define RS485_RETRY       1u

#endif /* APP_CONFIG_H */
