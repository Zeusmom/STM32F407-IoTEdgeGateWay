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

/* WiFi / broker 私有配置（不入库，见 App/app_secrets.h） */
#include "app_secrets.h"

/* ============================ MQTT 业务参数 ============================== */
#define CLOUD_CLIENT_ID       "edge-gw-001"
#define CLOUD_KEEPALIVE_S     30u
#define CLOUD_TOPIC_POST      "edge/property/post"   /* 上行：物模型属性 */
#define CLOUD_TOPIC_SET       "edge/property/set"    /* 下行：属性设置/命令 */
#define CLOUD_RECONNECT_MS    5000u                  /* 断线退避 */
#define CLOUD_PING_MS         20000u                 /* 心跳周期（keepalive 30s） */

#endif /* APP_CONFIG_H */
