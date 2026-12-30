#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* Fixed Ethernet connection to RK3568. B1 must be ON for RMII REF_CLK. */
#include "app_secrets.h"

#define APP_FW_VERSION "v0.15"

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

/* lwIP DNS is disabled; use static IPv4 addresses for SNTP. */
#define NTP_PORT  123u
#define NTP_IP_1  NET_GATEWAY_IP
#define NTP_IP_2  "203.107.6.88"
#define NTP_IP_3  "120.25.115.20"

/* PA2 is ETH_MDIO, so the board USART2/MAX485 path is disabled. */
#define SENSOR_EN_RS485   0
#define RS485_ADDR        1u
#define RS485_BAUD        9600u
#define RS485_TIMEOUT_MS  200u
#define RS485_RETRY       1u

#endif /* APP_CONFIG_H */
