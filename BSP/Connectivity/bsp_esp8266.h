/**
  ******************************************************************************
  * @file    bsp_esp8266.h
  * @brief   ESP8266（AT 固件）驱动 —— USART6 PC6(TX)/PC7(RX)
  *
  *  设计要点：
  *  - USART6 单字节中断接收 + 1024B 环形缓冲（115200 下 CPU 占用约 1%）
  *  - 普通模式（AT+CIPMODE=0）+ AT+CIPSEND=<len>，不用透传：
  *      AT 随时可响应，下行用 +IPD,<len>: 明确分帧，自愈简单
  *  - 所有等待都 vTaskDelay(1) 让出 CPU，不忙等
  *  - 连接参数在 App/app_secrets.h
  ******************************************************************************
  */
#ifndef BSP_ESP8266_H
#define BSP_ESP8266_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdint.h>

/* 初始化：启动 USART6 中断接收（任务上下文中调用一次） */
void esp_init(void);

/* 退出透传：发 "+++" 后静默 1.2s（兼容模块残留透传态） */
void esp_escape(void);

/* 处理 UART 收到的字节（AT 行 / +IPD 数据）。
 * 空闲轮询下行时必须在任务循环里定期调用。 */
void esp_process(void);

/* 发送一条 AT 指令（cmd 必须自带 \r\n）。
 * expect: 期望出现的应答关键字，如 "OK"；成功返回 0，错误 -1，超时 -2 */
int esp_cmd(const char *cmd, const char *expect, uint32_t timeout_ms);

/* 发送一条 AT 指令并等待 '>'（AT+CIPSEND 用）。
 * 返回 0=收到 '>'，-1=ERROR，-2=超时 */
int esp_cmd_prompt(const char *cmd, uint32_t timeout_ms);

/* TCP 发送：内部完成 AT+CIPSEND=<len> -> 等 '>' -> 发数据 -> 等 SEND OK */
int esp_tcp_send(const uint8_t *data, uint16_t len);

/* 从 MQTT 数据流（+IPD 提取后的纯 TCP 字节）读 1 字节。
 * 返回 1=读到，0=暂无 */
int esp_mqtt_read(uint8_t *b);

/* MQTT 流中是否有待处理字节（1=有） */
int esp_mqtt_available(void);

/* 从 MQTT 流批量读取，返回实际读取字节数（OTA 下载用） */
int esp_mqtt_read_buf(uint8_t *buf, int maxlen);

/* 读取并清除“MQTT 环形缓冲溢出”标志（OTA 必须检查，溢出则中止） */
int esp_mqtt_take_overflow(void);

/* AT 固件版本（AT+GMR 的 "AT version:..." 行，未取到返回空串） */
const char *esp_version(void);

/* 清空全部收发缓冲（重连/复位前调用） */
void esp_flush(void);

/* 最近一次 AT 应答行（调试用，返回只读指针） */
const char *esp_last_line(void);

/* 链路丢失事件（收到 CLOSED / WIFI DISCONNECT 置位，读取后清零） */
int esp_take_link_lost(void);

/* 清链路丢失标志（主动 CIPCLOSE / CIPSTART 成功后调用，避免误判） */
void esp_clear_link_lost(void);

/* 取 AT+CIFSR 解析到的本机 IP（1=有效） */
int esp_sta_ip(char *out, uint8_t outlen);

#ifdef __cplusplus
}
#endif

#endif /* BSP_ESP8266_H */
