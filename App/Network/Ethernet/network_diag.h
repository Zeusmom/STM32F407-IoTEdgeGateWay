/**
  ******************************************************************************
  * @file    network_diag.h
  * @brief   网络任务的周期诊断入口
  *
  *  - 传入当前系统节拍、连接状态和本轮授时结果，离线时仍累计运行时间。
  *  - 诊断发送节奏独立于传感器上报周期，恢复连接后立即尝试发送。
  ******************************************************************************
  */
#ifndef NETWORK_DIAG_H
#define NETWORK_DIAG_H

#include <stdint.h>

void network_diag_step(uint32_t now, uint8_t online, int sync_result);

#endif
