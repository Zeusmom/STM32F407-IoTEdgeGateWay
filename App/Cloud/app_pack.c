/**
  ******************************************************************************
  * @file    app_pack.c
  * @brief   将一帧传感器快照编码为上行 JSON
  *
  *  - 用采样序号作为报文编号，授时后才附加打包时的 UTC 秒和毫秒。
  *  - 各通道按有效位独立格式化，缺测写成字符串 "null"，保留真实零值。
  *  - 输出缓冲区由调用者提供，临时字符串和对象树在本次调用内释放。
  ******************************************************************************
  */
#include "app_fixed.h"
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

    char id_str[12];
    snprintf(id_str, sizeof(id_str), "%lu", (unsigned long)msg->seq);
    cJSON_AddStringToObject(root, "id", id_str);

    /* 仅在授时后附带 UTC 秒和毫秒。 */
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
        app_format_x10(val, sizeof(val), msg->temp_x10);
        cJSON_AddStringToObject(params, "temp", val);
        app_format_x10(val, sizeof(val), msg->humi_x10);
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

    /* 外接光照原值为毫勒克斯，余数左侧补零，保证 1005 显示为 1.005。 */
    if (msg->rs_lux_valid)
    {
        snprintf(val, sizeof(val), "%lu.%03lu",
                 (unsigned long)(msg->rs_mlux / 1000u), (unsigned long)(msg->rs_mlux % 1000u));
        cJSON_AddStringToObject(params, "lux_ext", val);
    }
    else cJSON_AddStringToObject(params, "lux_ext", "null");

    /* 气压（BMP280）：Pa 转 hPa 一位小数，失败报 null */
    if (msg->press_valid)
    {
        uint32_t hpax10 = msg->press_pa / 10u;      /* 例如 101320 帕换算为 1013.2 百帕 */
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
        app_format_x10(val, sizeof(val), msg->rs_temp_x10);
        cJSON_AddStringToObject(params, "temp_ext", val);

        app_format_x10(val, sizeof(val), msg->rs_humi_x10);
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
