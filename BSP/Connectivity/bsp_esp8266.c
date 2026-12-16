/**
  ******************************************************************************
  * @file    bsp_esp8266.c
  * @brief   ESP-01S AT 驱动实现（普通模式 + CIPSEND，非透传）
  *
  *  数据通路：
  *    USART6 RX 中断 -> 1024B 环形缓冲 -> 行解析
  *      - AT 应答行：匹配期望关键字（OK/ERROR/ready...）
  *      - "+IPD,<len>:"：其后 len 字节是纯 TCP 数据，转入 MQTT 环形流
  *    AT+CIPSEND=<len> -> '>' -> 原始字节 -> "SEND OK"
  * ******************************************************************************
  */
#include "bsp_esp8266.h"
#include "bsp_tvoc301.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>
#include <stdio.h>

extern UART_HandleTypeDef huart6;

#define ESP_UART_RING_SIZE   2048u
#define ESP_LINE_MAX         192u
#define ESP_MQTT_RING_SIZE   8192u   /* OTA 下载期间缓冲 +IPD 数据 */

/* ---------------- UART 接收环形缓冲（ISR 写，任务读） ---------------- */
static volatile uint8_t  s_uart_ring[ESP_UART_RING_SIZE];
static volatile uint16_t s_uart_head = 0;
static volatile uint16_t s_uart_tail = 0;
static uint8_t           s_rx_byte;

/* ---------------- AT 行解析状态 ---------------- */
static char     s_line[ESP_LINE_MAX];
static uint16_t s_line_len = 0;

static char              s_last_line[ESP_LINE_MAX];
static const char       *s_expect = NULL;       /* 当前期望关键字 */
static volatile uint8_t  s_expect_result = 0;   /* 0=等待 1=命中 2=ERROR */
static volatile uint8_t  s_got_prompt = 0;      /* 收到 '>' */
static volatile uint8_t  s_link_lost = 0;       /* CLOSED / WIFI DISCONNECT */
static char              s_sta_ip[20];
static char              s_version[48];

/* ---------------- +IPD 数据流（纯 TCP 字节） ---------------- */
static volatile uint8_t  s_mqtt_ring[ESP_MQTT_RING_SIZE];
static volatile uint16_t s_mqtt_head = 0;
static volatile uint16_t s_mqtt_tail = 0;
static volatile uint8_t  s_mqtt_overflow = 0;
static int32_t           s_ipd_left = 0;

/* ============================ 内部工具 ================================ */

static void mqtt_push(uint8_t b)
{
    uint16_t next = (uint16_t)((s_mqtt_head + 1u) % ESP_MQTT_RING_SIZE);
    if (next != s_mqtt_tail)
    {
        s_mqtt_ring[s_mqtt_head] = b;
        s_mqtt_head = next;
    }
    else
    {
        /* 满了：记录溢出并丢最旧字节，OTA 收到溢出必须中止 */
        s_mqtt_overflow = 1;
        s_mqtt_tail = (uint16_t)((s_mqtt_tail + 1u) % ESP_MQTT_RING_SIZE);
        s_mqtt_ring[s_mqtt_head] = b;
        s_mqtt_head = next;
    }
}

/* 解析 "+IPD,<len>"（':' 之前的部分），成功返回 1 */
static int ipd_parse(const char *s, int32_t *out_len)
{
    const char *p = strstr(s, "+IPD,");
    int32_t n = 0;
    int digits = 0;

    if (p == NULL) return 0;
    p += 5;
    while (*p >= '0' && *p <= '9')
    {
        n = n * 10 + (*p - '0');
        p++;
        digits++;
        if (n > 4096) return 0;     /* 异常长度，忽略 */
    }
    if (digits == 0) return 0;
    *out_len = n;
    return 1;
}

static void parse_staip(const char *line)
{
    const char *p = strstr(line, "STAIP");
    const char *start;
    size_t n;

    if (p == NULL) return;
    p += 5;
    while (*p != '\0' && *p != '"' && !(*p >= '0' && *p <= '9')) p++;
    if (*p == '"') p++;
    start = p;
    while (*p == '.' || (*p >= '0' && *p <= '9')) p++;

    n = (size_t)(p - start);
    if (n == 0 || n >= sizeof(s_sta_ip)) return;
    memcpy(s_sta_ip, start, n);
    s_sta_ip[n] = '\0';
}

/* 一行结束：更新最近应答、检查期望关键字/链路事件 */
static void line_done(void)
{
    s_line[s_line_len] = '\0';

    if (s_line_len > 0)
    {
        strncpy(s_last_line, s_line, sizeof(s_last_line) - 1u);
        s_last_line[sizeof(s_last_line) - 1u] = '\0';

        parse_staip(s_line);

        /* AT+GMR 的版本行："AT version:1.7.4.0(...)" */
        if (strncmp(s_line, "AT version:", 11) == 0)
        {
            strncpy(s_version, s_line, sizeof(s_version) - 1u);
            s_version[sizeof(s_version) - 1u] = '\0';
        }

        if (strstr(s_line, "CLOSED") != NULL ||
            strstr(s_line, "WIFI DISCONNECT") != NULL)
        {
            s_link_lost = 1;
        }

        if (s_expect != NULL)
        {
            if (strstr(s_line, s_expect) != NULL)
            {
                s_expect_result = 1;
            }
            else if (strstr(s_line, "ERROR") != NULL ||
                     strstr(s_line, "FAIL") != NULL)
            {
                s_expect_result = 2;
            }
        }
    }
    s_line_len = 0;
}

/* 把 UART 环形缓冲里的字节全部消费掉（任务上下文） */
static void esp_poll(void)
{
    while (s_uart_tail != s_uart_head)
    {
        uint8_t b = s_uart_ring[s_uart_tail];
        s_uart_tail = (uint16_t)((s_uart_tail + 1u) % ESP_UART_RING_SIZE);

        /* 正在接收 +IPD 数据：原样进 MQTT 流 */
        if (s_ipd_left > 0)
        {
            mqtt_push(b);
            s_ipd_left--;
            continue;
        }

        if (b == '\n')
        {
            line_done();
        }
        else if (b == '\r')
        {
            /* 忽略 */
        }
        else if (b == '>')
        {
            s_got_prompt = 1;
        }
        else if (b == ':')
        {
            int32_t n;
            s_line[s_line_len] = '\0';
            if (ipd_parse(s_line, &n))
            {
                s_ipd_left = n;
                s_line_len = 0;
            }
            else if (s_line_len < ESP_LINE_MAX - 1u)
            {
                s_line[s_line_len++] = (char)b;
            }
        }
        else
        {
            if (s_line_len < ESP_LINE_MAX - 1u)
            {
                s_line[s_line_len++] = (char)b;
            }
            else
            {
                s_line_len = 0;     /* 行太长：丢弃，避免溢出 */
            }
        }
    }
}

/* 对外：任务循环里主动处理已到达的字节（下行轮询用） */
void esp_process(void)
{
    esp_poll();
}

/* 阻塞发送（中断发送 + 让出 CPU 等待完成） */
static int esp_send_raw(const uint8_t *d, uint16_t n)
{
    uint32_t start;

    if (n == 0u) return 0;
    if (HAL_UART_Transmit_IT(&huart6, (uint8_t *)d, n) != HAL_OK) return -1;

    start = (uint32_t)xTaskGetTickCount();
    while (huart6.gState != HAL_UART_STATE_READY)
    {
        esp_poll();
        if (((uint32_t)xTaskGetTickCount() - start) > pdMS_TO_TICKS(2000u))
        {
            return -2;
        }
        vTaskDelay(1);
    }
    return 0;
}

/* 只等待某个关键字出现（不发送新指令） */
static int esp_wait_token(const char *token, uint32_t timeout_ms)
{
    uint32_t start = (uint32_t)xTaskGetTickCount();

    s_expect = token;
    s_expect_result = 0;

    while (((uint32_t)xTaskGetTickCount() - start) < pdMS_TO_TICKS(timeout_ms))
    {
        esp_poll();
        if (s_expect_result == 1) { s_expect = NULL; return 0; }
        if (s_expect_result == 2) { s_expect = NULL; return -1; }
        vTaskDelay(1);
    }
    s_expect = NULL;
    return -2;
}

/* ============================ 对外接口 ================================ */

void esp_init(void)
{
    esp_flush();
    (void)HAL_UART_Receive_IT(&huart6, &s_rx_byte, 1);
}

void esp_escape(void)
{
    (void)esp_send_raw((const uint8_t *)"+++", 3);
    vTaskDelay(pdMS_TO_TICKS(1200));
}

int esp_cmd(const char *cmd, const char *expect, uint32_t timeout_ms)
{
    uint32_t start = (uint32_t)xTaskGetTickCount();

    s_expect = expect;
    s_expect_result = 0;
    s_got_prompt = 0;

    if (esp_send_raw((const uint8_t *)cmd, (uint16_t)strlen(cmd)) != 0)
    {
        s_expect = NULL;
        return -1;
    }

    while (((uint32_t)xTaskGetTickCount() - start) < pdMS_TO_TICKS(timeout_ms))
    {
        esp_poll();
        if (s_expect_result == 1) { s_expect = NULL; return 0; }
        if (s_expect_result == 2) { s_expect = NULL; return -1; }
        vTaskDelay(1);
    }
    s_expect = NULL;
    return -2;
}

int esp_cmd_prompt(const char *cmd, uint32_t timeout_ms)
{
    uint32_t start = (uint32_t)xTaskGetTickCount();

    /* 占位关键字：永不命中，但仍能通过 ERROR/FAIL 判失败 */
    s_expect = "__prompt__";
    s_expect_result = 0;
    s_got_prompt = 0;

    if (esp_send_raw((const uint8_t *)cmd, (uint16_t)strlen(cmd)) != 0)
    {
        s_expect = NULL;
        return -1;
    }

    while (((uint32_t)xTaskGetTickCount() - start) < pdMS_TO_TICKS(timeout_ms))
    {
        esp_poll();
        if (s_got_prompt)
        {
            s_got_prompt = 0;
            s_expect = NULL;
            return 0;
        }
        if (s_expect_result == 2)
        {
            s_expect = NULL;
            return -1;
        }
        vTaskDelay(1);
    }
    s_expect = NULL;
    return -2;
}

int esp_tcp_send(const uint8_t *data, uint16_t len)
{
    char cmd[32];
    int r;

    (void)snprintf(cmd, sizeof(cmd), "AT+CIPSEND=%u\r\n", (unsigned)len);

    r = esp_cmd_prompt(cmd, 2000u);
    if (r != 0) return r;

    r = esp_send_raw(data, len);
    if (r != 0) return -3;

    return esp_wait_token("SEND OK", 3000u);
}

int esp_mqtt_read(uint8_t *b)
{
    if (s_mqtt_tail == s_mqtt_head) return 0;
    *b = s_mqtt_ring[s_mqtt_tail];
    s_mqtt_tail = (uint16_t)((s_mqtt_tail + 1u) % ESP_MQTT_RING_SIZE);
    return 1;
}

int esp_mqtt_available(void)
{
    return (s_mqtt_tail != s_mqtt_head) ? 1 : 0;
}

int esp_mqtt_read_buf(uint8_t *buf, int maxlen)
{
    int n = 0;

    if (buf == NULL || maxlen <= 0)
    {
        return 0;
    }

    while (n < maxlen && s_mqtt_tail != s_mqtt_head)
    {
        buf[n++] = s_mqtt_ring[s_mqtt_tail];
        s_mqtt_tail = (uint16_t)((s_mqtt_tail + 1u) % ESP_MQTT_RING_SIZE);
    }
    return n;
}

int esp_mqtt_take_overflow(void)
{
    int v = (int)s_mqtt_overflow;
    s_mqtt_overflow = 0;
    return v;
}

const char *esp_version(void)
{
    return s_version;
}

void esp_flush(void)
{
    __disable_irq();
    s_uart_head = 0;
    s_uart_tail = 0;
    s_mqtt_head = 0;
    s_mqtt_tail = 0;
    s_mqtt_overflow = 0;
    s_ipd_left = 0;
    s_line_len = 0;
    s_got_prompt = 0;
    s_link_lost = 0;
    s_last_line[0] = '\0';
    s_sta_ip[0] = '\0';
    s_version[0] = '\0';
    __enable_irq();
}

const char *esp_last_line(void)
{
    return s_last_line;
}

int esp_take_link_lost(void)
{
    int v = (int)s_link_lost;
    s_link_lost = 0;
    return v;
}

void esp_clear_link_lost(void)
{
    s_link_lost = 0;
}

int esp_sta_ip(char *out, uint8_t outlen)
{
    size_t n;

    if (out == NULL || outlen == 0u) return 0;
    n = strlen(s_sta_ip);
    if (n == 0u || n >= outlen) { out[0] = '\0'; return 0; }
    memcpy(out, s_sta_ip, n + 1u);
    return 1;
}

/* ============================ HAL 回调 ================================ */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART6)
    {
        uint16_t next = (uint16_t)((s_uart_head + 1u) % ESP_UART_RING_SIZE);
        if (next != s_uart_tail)
        {
            s_uart_ring[s_uart_head] = s_rx_byte;
            s_uart_head = next;
        }
        (void)HAL_UART_Receive_IT(&huart6, &s_rx_byte, 1);
    }
#if TVOC301_ENABLED
    else if (huart->Instance == USART3)
    {
        tvoc301_rx_isr();          /* 气体模块：环形缓冲 + 拼帧 */
    }
#endif
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART6)
    {
        (void)HAL_UART_AbortReceive(huart);
        (void)HAL_UART_Receive_IT(&huart6, &s_rx_byte, 1);
    }
#if TVOC301_ENABLED
    else if (huart->Instance == USART3)
    {
        tvoc301_error_isr();
    }
#endif
}
