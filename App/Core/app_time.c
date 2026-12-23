/**
  ******************************************************************************
  * @file    app_time.c
  * @brief   RTC 走时 + NTP 授时落盘实现
  *
  *  - utc_sec -> 年月日时分秒用 civil_from_days 算法（纯整数，无浮点）
  *  - 授时标志写 RTC 备份寄存器 DR1：MCU 复位保留、掉电自动丢失，
  *    无需额外 RAM/EEPROM 状态（CubeMX 不可勾 Reset Backup Domain）
  *  - HAL_RTC_GetTime 后必须跟 GetDate（释放影子寄存器，官方勘误要求）
  ******************************************************************************
  */
#include "app_time.h"
#include "main.h"
#include "stm32f4xx_hal.h"

extern RTC_HandleTypeDef hrtc;

#define TIME_TZ_OFFSET_S   (8u * 3600u)      /* 东八区 */
#define TIME_SYNC_MAGIC    0x5A5Au           /* DR1 授时标志 */
#define TIME_MIN_YEAR      2024u             /* 低于此年份视为未授时 */

/* 1970-01-01 起的秒 -> 公历日期时间。Howard Hinnant civil_from_days */
static void epoch_to_utc(uint32_t epoch, app_time_t *t)
{
    uint32_t days = epoch / 86400u;
    uint32_t secs = epoch % 86400u;
    uint32_t y, m, d, era, doe, yoe, doy, mp;

    t->hour = (uint8_t)(secs / 3600u);
    t->min  = (uint8_t)((secs / 60u) % 60u);
    t->sec  = (uint8_t)(secs % 60u);

    days += 719468u;                       /* 1970-01-01 的纪元偏移 */
    era  = days / 146097u;
    doe  = days - era * 146097u;           /* [0, 146096] */
    yoe  = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    y    = yoe + era * 400u;
    doy  = doe - (365u * yoe + yoe / 4u - yoe / 100u);   /* [0, 365] */
    mp   = (5u * doy + 2u) / 153u;
    d    = doy - (153u * mp + 2u) / 5u + 1u;             /* [1, 31] */
    m    = (mp < 10u) ? (mp + 3u) : (mp - 9u);
    if (m <= 2u) y++;

    t->year  = (uint16_t)y;
    t->month = (uint8_t)m;
    t->day   = (uint8_t)d;
}

/* 星期换算：1970-01-01 是星期四；RTC 约定 1=周一 ... 7=周日 */
static uint8_t epoch_weekday(uint32_t epoch)
{
    uint32_t dow0 = (epoch / 86400u + 4u) % 7u;   /* 0=周日 */
    return (uint8_t)((dow0 == 0u) ? 7u : dow0);
}

int app_time_set_beijing(uint32_t utc_sec)
{
    uint32_t bj = utc_sec + TIME_TZ_OFFSET_S;
    app_time_t t;
    RTC_TimeTypeDef st = {0};
    RTC_DateTypeDef sd = {0};

    epoch_to_utc(bj, &t);

    st.Hours   = t.hour;
    st.Minutes = t.min;
    st.Seconds = t.sec;

    sd.Year    = (uint8_t)(t.year - 2000u);
    sd.Month   = t.month;
    sd.Date    = t.day;
    sd.WeekDay = epoch_weekday(bj);

    if (HAL_RTC_SetTime(&hrtc, &st, RTC_FORMAT_BIN) != HAL_OK) return -1;
    if (HAL_RTC_SetDate(&hrtc, &sd, RTC_FORMAT_BIN) != HAL_OK) return -1;

    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, TIME_SYNC_MAGIC);
    return 0;
}

int app_time_is_synced(void)
{
    return (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1) == TIME_SYNC_MAGIC) ? 1 : 0;
}

int app_time_get(app_time_t *out)
{
    RTC_TimeTypeDef st;
    RTC_DateTypeDef sd;

    if (out == NULL || !app_time_is_synced()) return 0;

    if (HAL_RTC_GetTime(&hrtc, &st, RTC_FORMAT_BIN) != HAL_OK) return 0;
    (void)HAL_RTC_GetDate(&hrtc, &sd, RTC_FORMAT_BIN);   /* 必须读，否则时间冻结 */

    if ((uint32_t)sd.Year + 2000u < TIME_MIN_YEAR) return 0;   /* 掉电后日历回退 */

    out->year  = (uint16_t)(2000u + sd.Year);
    out->month = sd.Month;
    out->day   = sd.Date;
    out->hour  = st.Hours;
    out->min   = st.Minutes;
    out->sec   = st.Seconds;
    return 1;
}

/* 公历日期 -> 距 1970-01-01 的天数（Howard Hinnant days_from_civil） */
static uint32_t days_from_civil(uint32_t y, uint32_t m, uint32_t d)
{
    uint32_t era, yoe, doy, doe;

    if (m <= 2u)
    {
        y -= 1u;
    }
    era = y / 400u;
    yoe = y - era * 400u;
    doy = (153u * ((m > 2u) ? (m - 3u) : (m + 9u)) + 2u) / 5u + d - 1u;
    doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097u + doe - 719468u;
}

uint32_t app_time_get_utc(void)
{
    app_time_t t;
    uint32_t   bj;

    if (!app_time_get(&t))
    {
        return 0u;
    }

    bj  = days_from_civil(t.year, t.month, t.day) * 86400u;
    bj += (uint32_t)t.hour * 3600u + (uint32_t)t.min * 60u + t.sec;
    return (bj >= TIME_TZ_OFFSET_S) ? (bj - TIME_TZ_OFFSET_S) : 0u;
}
