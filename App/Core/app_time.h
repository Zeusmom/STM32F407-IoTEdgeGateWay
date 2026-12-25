/**
  ******************************************************************************
  * @file    app_time.h
  * @brief   系统时间：ESP8266 NTP 授时 + STM32 RTC 走时（Step29 方案 C）
  *
  *  授时：WiFi 连上后由 app_cloud 临时 UDP 取 NTP 时间，调
  *  app_time_set_beijing() 写入 RTC（东八区）。
  *  走时：硬件 RTC（LSE 32.768kHz）。MCU 复位（OTA/看门狗）不停走，
  *  只有整机掉电才丢时间；授时标志存备份寄存器 DR1，同样掉电才丢。
  *  未授时时 app_time_get() 返回无效，界面显示 "--:--:--"。
  ******************************************************************************
  */
#ifndef APP_TIME_H
#define APP_TIME_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

typedef struct
{
    uint16_t year;     /* 公历年，如 2026 */
    uint8_t  month;    /* 1~12 */
    uint8_t  day;      /* 1~31 */
    uint8_t  hour;     /* 0~23（北京时间） */
    uint8_t  min;      /* 0~59 */
    uint8_t  sec;      /* 0~59 */
} app_time_t;

/* 写入北京时间（UTC 秒 + 8h 换算后设 RTC，并置授时标志）。0=成功 */
int app_time_set_beijing(uint32_t utc_sec);

/* 同上，但带上 UTC 秒的小数部分（毫秒）：RTC 只能存整秒，这里按四舍五入写入，
 * 并把取整误差记进毫秒锚点，使 app_time_get_ms() 推算出的毫秒与真实秒边界对齐
 * （否则 RTC 会稳定滞后 0~999ms，ts 整体慢将近 1 秒）。0=成功 */
int app_time_set_beijing_frac(uint32_t utc_sec, uint16_t frac_ms);

/* 读取当前时间。返回 1=有效（已授时且 RTC 正常），0=无效 */
int app_time_get(app_time_t *out);

/* 是否已完成授时（备份寄存器 DR1 标志） */
int app_time_is_synced(void);

/* 当前 UTC 秒（1970 起）。未授时返回 0 */
uint32_t app_time_get_utc(void);

/* 当前 UTC 秒 + 秒内毫秒（0~999）。返回 1=有效，0=未授时。
 * RTC 只到秒，毫秒用「授时那一刻的 tick 锚点 + RTC 已走过的整秒」推算，
 * 每次 SNTP 授时都会重置锚点（含写 RTC 时被截掉的小数），误差只累积在一个周期内 */
int app_time_get_utc_frac(uint32_t *out_sec, uint16_t *out_ms);

#ifdef __cplusplus
}
#endif

#endif /* APP_TIME_H */
