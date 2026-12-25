/**
  ******************************************************************************
  * @file    app_pack.c
  * @brief   应用层 JSON 封包实现（Step15）
  *
  *  设计要点：
  *  - cJSON 内存钩子挂 FreeRTOS 堆（heap_4）：cJSON 分配可统计、碎片可控，
  *    避免 newlib 默认堆与 FreeRTOS 堆混用
  *  - 数值以字符串承载（"25.5"）：cJSON_CreateNumber 打印走 %g 需浮点
  *    printf 支持（nano.specs 默认无），字符串方案零浮点依赖
  *  - 本任务（sensor 上下文）串行使用，无并发问题；将来上云任务如并发
  *    打包需各自持独立缓冲，cJSON 对象本身即建即删
  * ******************************************************************************
  */
#include "app_pack.h"
#include "app_time.h"
#include "cJSON.h"
#include "FreeRTOS.h"
#include <stdio.h>
#include <string.h>

void app_pack_init(void)
{
    cJSON_Hooks hooks =
    {
        .malloc_fn = pvPortMalloc,
        .free_fn   = vPortFree,
    };
    cJSON_InitHooks(&hooks);
}

int app_pack_sensor_json(const sensor_msg_t *msg, char *out, uint32_t out_size)
{
    if (msg == NULL || out == NULL || out_size < 16u)
    {
        return -1;
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        return -1;
    }

    /* id：采样序号（OneNET 用来匹配 reply；字符串格式） */
    char id_str[12];
    snprintf(id_str, sizeof(id_str), "%lu", (unsigned long)msg->seq);
    cJSON_AddStringToObject(root, "id", id_str);

    /* ts：UTC 秒，仅 RTC 已授时时带上。整数在 cJSON 里走 "%d" 分支，
     * 不依赖浮点 printf；上位机可用它对齐时间轴，未授时则不带该字段。
     * 另带 ms（0~999）：RTC 只到秒，毫秒由 tick 锚点推算，网关拼成 ts + ms/1000 */
    {
        uint32_t ts = 0u;
        uint16_t ms = 0u;

        if (app_time_get_utc_frac(&ts, &ms))
        {
            cJSON_AddNumberToObject(root, "ts", (double)ts);
            cJSON_AddNumberToObject(root, "ms", (double)ms);
        }
    }

    cJSON *params = cJSON_CreateObject();
    if (params == NULL)
    {
        cJSON_Delete(root);
        return -1;
    }
    cJSON_AddItemToObject(root, "params", params);

    if (msg->valid)
    {
        char val[16];
        snprintf(val, sizeof(val), "%d.%d", msg->temp_int, msg->temp_dec);
        cJSON_AddStringToObject(params, "temp", val);
        snprintf(val, sizeof(val), "%d.%d", msg->humi_int, msg->humi_dec);
        cJSON_AddStringToObject(params, "humi", val);
    }
    else
    {
        cJSON_AddStringToObject(params, "temp", "null");
        cJSON_AddStringToObject(params, "humi", "null");
    }

    /* 光照：采样失败时上报 null，不伪造 0 */
    char val[16];
    if (msg->lux_valid)
    {
        snprintf(val, sizeof(val), "%u", (unsigned)msg->lux);
        cJSON_AddStringToObject(params, "lux", val);
    }
    else
    {
        cJSON_AddStringToObject(params, "lux", "null");
    }

    /* 气压（BMP280）：Pa 转 hPa 一位小数，失败报 null */
    if (msg->press_valid)
    {
        uint32_t hpax10 = msg->press_pa / 10u;      /* 101320Pa → 10132 (0.1hPa) */
        snprintf(val, sizeof(val), "%lu.%lu",
                 (unsigned long)(hpax10 / 10u), (unsigned long)(hpax10 % 10u));
        cJSON_AddStringToObject(params, "press", val);
    }
    else
    {
        cJSON_AddStringToObject(params, "press", "null");
    }

    /* 外部 RS485 变送器温湿度（KTH2-R）：同样失败报 null，不伪造 0 */
    if (msg->rs_valid)
    {
        int16_t rt = msg->rs_temp_x10;
        const char *sg = (rt < 0) ? "-" : "";
        if (rt < 0)
        {
            rt = (int16_t)(-rt);
        }
        snprintf(val, sizeof(val), "%s%d.%d", sg, rt / 10, rt % 10);
        cJSON_AddStringToObject(params, "temp_ext", val);

        snprintf(val, sizeof(val), "%u.%u",
                 (unsigned)(msg->rs_humi_x10 / 10u),
                 (unsigned)(msg->rs_humi_x10 % 10u));
        cJSON_AddStringToObject(params, "humi_ext", val);
    }
    else
    {
        cJSON_AddStringToObject(params, "temp_ext", "null");
        cJSON_AddStringToObject(params, "humi_ext", "null");
    }

    /* 打印成紧凑文本，拷到调用方缓冲后立即释放（不在 FreeRTOS 堆滞留） */
    char *printed = cJSON_PrintUnformatted(root);
    int len = -1;
    if (printed != NULL)
    {
        if (strlen(printed) < out_size)
        {
            strcpy(out, printed);
            len = (int)strlen(out);
        }
        cJSON_free(printed);
    }
    cJSON_Delete(root);
    return len;
}

int app_pack_validate(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (root == NULL)
    {
        return -1;
    }
    cJSON_Delete(root);
    return 0;
}
