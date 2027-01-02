/**
  ******************************************************************************
  * @file    ip4_addr.h
  * @brief   升级传输测试使用的网络地址类型与解析声明
  *
  *  - 保留连接流程所需的地址结构，具体解析行为由测试代码提供。
  *  - 测试地址只参与模拟连接参数检查，无需配置真实网卡。
  ******************************************************************************
  */
#ifndef OTA_HOST_IP4_ADDR_H
#define OTA_HOST_IP4_ADDR_H

#include <stdint.h>
typedef struct { uint32_t addr; } ip4_addr_t;
int ip4addr_aton(const char *text, ip4_addr_t *addr);

#endif
