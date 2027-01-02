/**
  ******************************************************************************
  * @file    app_pack.h
  * @brief   遥测报文的内存初始化与编码接口
  *
  *  - 创建任务前注册一次内存钩子，后续编码使用 FreeRTOS 堆。
  *  - 输出容量包括结尾的空字符，成功返回的长度只统计有效载荷。
  ******************************************************************************
  */
#ifndef APP_PACK_H
#define APP_PACK_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "app_msg.h"

/* 保持 RK3568 的字符串读数格式，无效值为字符串 "null"。 */
#define APP_PACK_JSON_SIZE  241u /* 缓存槽可存 240 字节载荷，另留一字节放字符串结束符。 */

/* 初始化：cJSON 内存钩子挂到 FreeRTOS 堆（创建任务前调用一次） */
void app_pack_init(void);

/* 打包 sensor_msg_t -> out（NUL 结尾），返回字符串长度，失败返回 -1 */
int app_pack_sensor_json(const sensor_msg_t *msg, char *out, uint32_t out_size);

#ifdef __cplusplus
}
#endif

#endif /* APP_PACK_H */
