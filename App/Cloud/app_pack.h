/**
  ******************************************************************************
  * @file    app_pack.h
  * @brief   应用层 JSON 封包（Step15）：sensor_msg_t -> OneNET 物模型 JSON
  *
  *  输出格式（OneNET 物模型 onejson 上报，数值以字符串承载——规避
  *  newlib-nano printf 无浮点支持，不依赖 -u _printf_float）：
  *    {"id":"123","params":{"temp":"25.5","humi":"56.0"}}
  *  id 用 seq 递增，OneNET 侧用于匹配回复；三通道（ETH/MN316/ESP8266）共用。
  * ******************************************************************************
  */
#ifndef APP_PACK_H
#define APP_PACK_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "app_msg.h"

/* 上报 JSON 缓冲区大小（OneNET 单条上报 ≤ 数百字节，留足余量） */
#define APP_PACK_JSON_SIZE  192u

/* 初始化：cJSON 内存钩子挂到 FreeRTOS 堆（任务创建后、首次打包前调用一次） */
void app_pack_init(void);

/* 打包 sensor_msg_t -> out（NUL 结尾），返回字符串长度，失败返回 -1 */
int app_pack_sensor_json(const sensor_msg_t *msg, char *out, uint32_t out_size);

/* 回读自检：cJSON_Parse 验证 JSON 合法性（返回 0=合法） */
int app_pack_validate(const char *json);

#ifdef __cplusplus
}
#endif

#endif /* APP_PACK_H */
