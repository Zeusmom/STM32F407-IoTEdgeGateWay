/**
  ******************************************************************************
  * @file    telemetry.h
  * @brief   遥测轮询、确认超时和实时上报状态查询
  *
  *  - 网络任务传入当前系统节拍和会话状态，统一推进实时上报与缓存补传。
  *  - 超时检查覆盖两条发送路径；实时确认标志在断线后清零。
  ******************************************************************************
  */
#ifndef CLOUD_TELEMETRY_H
#define CLOUD_TELEMETRY_H

#include <stdint.h>

void telemetry_step(uint32_t now, uint8_t online);
int telemetry_has_timed_out(uint32_t now);
/* 本次 MQTT 会话中，实时上报至少收到一次 PUBACK。 */
int telemetry_live_acked(void);

#endif
