#ifndef CLOUD_COMMAND_H
#define CLOUD_COMMAND_H

#include <stdint.h>

#define CLOUD_COMMAND_MAX_PAYLOAD 160u

/* 仅限网络任务：接收回调只入队，每轮轮询最多执行一条。 */
int command_enqueue(const char *payload, uint16_t length);
void command_step(uint8_t online);

#endif
