/**
  ******************************************************************************
  * @file    rs485_poll.c
  * @brief   分站轮询外接温湿度和光照变送器
  *
  *  - 先读 KTH2-R，再读 B-RS-L30；一站出错仍继续读取另一站。
  *  - 各站分别累计成功、超时及校验错误次数，配置期间暂停采样并保留历史统计。
  ******************************************************************************
  */
#include "rs485_poll.h"
#include "app_config.h"
#if SENSOR_EN_RS485 && !SENSOR_SIMULATE
#include "bsp_rs485.h"
#include "bsp_log.h"

static void record(rs_poll_stats_t *s, rs_result_t result, const char *name, unsigned addr)
{
    /* 总次数即将回绕时将本站统计一起清零，避免分项累计次数大于总次数。 */
    if (s->total == UINT32_MAX) *s = (rs_poll_stats_t){0};
    ++s->total;
    if (result == RS_OK) {
        if (s->ok == 0 || s->failures == 3)
            LOG_INFO("[485] %s addr=%u online\r\n", name, addr);
        ++s->ok;
        s->failures = 0;
    } else {
        if (result == RS_CRC) ++s->crc;
        if (result == RS_TIMEOUT) ++s->timeout;
        /* 连续失败计数停在三次，只在首次达到门限时报告离线，恢复后再允许下一次告警。 */
        if (s->failures < 3 && ++s->failures == 3)
            LOG_WARN("[485] %s addr=%u offline error=%d\r\n", name, addr, (int)result);
    }
}

void rs485_poll(sensor_msg_t *msg, int paused)
{
    static rs_poll_stats_t th, light;
    /* 暂停仅表示本轮未测量，不能据此增加任一从站的失败次数。 */
    msg->rs_valid = msg->rs_lux_valid = 0;
    if (!paused) {
        rs_result_t r = rs485_read_th(RS485_TH_ADDR, &msg->rs_temp_x10, &msg->rs_humi_x10);
        msg->rs_valid = r == RS_OK;
        record(&th, r, "KTH2-R", RS485_TH_ADDR);

        r = rs485_read_light(RS485_LUX_ADDR, &msg->rs_mlux);
        msg->rs_lux_valid = r == RS_OK;
        record(&light, r, "B-RS-L30", RS485_LUX_ADDR);
    }
    msg->rs_th_stats = th;
    msg->rs_light_stats = light;
}
#endif
