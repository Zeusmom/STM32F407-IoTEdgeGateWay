/**
  ******************************************************************************
  * @file    app_sntp.h
  * @brief   网口版 SNTP 授时（lwIP raw UDP，NO_SYS 轮询）
  *
  *  WiFi 版的授时走 ESP8266 AT 的 UDP 通道；网口版没有 AT，这里直接用
  *  lwIP 发 48 字节 SNTP 请求，成功则把 UTC 秒写进 STM32 RTC。
  ******************************************************************************
  */
#ifndef APP_SNTP_H
#define APP_SNTP_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint32_t requests;
    uint32_t sent;
    uint32_t replies;
    uint32_t timeouts;
    uint32_t send_errors;
    uint32_t alloc_errors;
    uint32_t pbuf_frees;
} app_sntp_stats_t;

/* 依次尝试 NTP_IP_1..3，任一成功即返回 0（已写 RTC）；全失败返回 -1。
 * 阻塞时间上限约 3×1.5s，内部持续推进 lwIP 并喂狗。 */
int app_sntp_sync(void);
void app_sntp_get_stats(app_sntp_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* APP_SNTP_H */
