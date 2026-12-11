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

    /* 超声波测距：超时/未完成时上报 null，不伪造 0 cm */
    char val[16];
    if (msg->distance_valid)
    {
        snprintf(val, sizeof(val), "%u cm", (unsigned)msg->distance_cm);
        cJSON_AddStringToObject(params, "dist", val);
    }
    else
    {
        cJSON_AddStringToObject(params, "dist", "null");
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
