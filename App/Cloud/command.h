/**
  ******************************************************************************
  * @file    command.h
  * @brief   网络任务与采集任务之间的命令接口
  *
  *  - 网络侧负责接收报文和发送回执，采集侧独占串口并返回操作结果。
  *  - 同一时刻只允许一项总线配置操作，普通采样无需经过命令队列。
  ******************************************************************************
  */
#ifndef CLOUD_COMMAND_H
#define CLOUD_COMMAND_H

#include <stdint.h>

#define CLOUD_COMMAND_MAX_PAYLOAD 160u

/* 仅限网络任务：接收回调只入队，每轮轮询最多执行一条。 */
int command_enqueue(const char *payload, uint16_t length);
void command_step(uint8_t online);

/* 一次只处理一个请求：网络任务投递，采集任务执行，网络任务回执。 */
typedef enum { RS_PROBE, RS_WRITE, RS_VERIFY } rs_action_t;
/* 采集任务取到操作后应调用完成接口；结果字符串由调用方保留，直到网络任务读取。 */
int command_rs_take(rs_action_t *action);
void command_rs_finish(const char *status);

#endif
