#ifndef APP_PACK_H
#define APP_PACK_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "app_msg.h"

/* 保持 RK3568 的字符串读数格式，无效值为字符串 "null"。 */
#define APP_PACK_JSON_SIZE  192u

/* 初始化：cJSON 内存钩子挂到 FreeRTOS 堆（创建任务前调用一次） */
void app_pack_init(void);

/* 打包 sensor_msg_t -> out（NUL 结尾），返回字符串长度，失败返回 -1 */
int app_pack_sensor_json(const sensor_msg_t *msg, char *out, uint32_t out_size);

#ifdef __cplusplus
}
#endif

#endif /* APP_PACK_H */
