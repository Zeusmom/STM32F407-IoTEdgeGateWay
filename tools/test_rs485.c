/**
  ******************************************************************************
  * @file    test_rs485.c
  * @brief   外接总线驱动、双从站轮询和光照改址的主机测试
  *
  *  - 模拟方向引脚、串口收发和时间推进，核对请求字节及异常后的接收状态。
  *  - 通过不同应答组合检查改址限制、写入结果不确定和两站独立故障统计。
  ******************************************************************************
  */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned TickType_t;
typedef int UART_HandleTypeDef;
typedef int HAL_StatusTypeDef;
typedef int GPIO_PinState;
enum { GPIOC, GPIO_PIN_SET, GPIO_PIN_RESET, RS485_DE_Pin=4, RS485_RE_Pin=8, HAL_OK=0 };
#define pdMS_TO_TICKS(ms) (ms)
#define __HAL_UART_CLEAR_OREFLAG(u) ((void)(u))
static unsigned tick, length;
static int level, fail_tx, fail_rx;
static uint8_t tx[8], response[16];
UART_HandleTypeDef huart6;
static TickType_t xTaskGetTickCount(void) { return tick; }
static void vTaskDelay(unsigned n) { tick += n; }
static void HAL_GPIO_WritePin(int port, int pins, int state)
{
    assert(port == GPIOC && pins == 12);
    level = state;
}
static int HAL_UART_Transmit(int *u, uint8_t *buf, unsigned n, unsigned timeout)
{
    assert(u == &huart6 && level == GPIO_PIN_SET && n == 8 && timeout);
    memcpy(tx, buf, n);
    return fail_tx;
}
static int HAL_UARTEx_ReceiveToIdle_IT(int *u, uint8_t *buf, unsigned n);
static void HAL_UART_AbortReceive(int *u) { assert(u == &huart6); }
#include "../BSP/Sensors/bsp_rs485.c"
#include "../App/Sensor/rs485_poll.c"

void log_write(log_level_t level, const char *fmt, ...) { (void)level; (void)fmt; }
static int setup_mode, writes;
static int polling, missing, bad_crc;
static int HAL_UARTEx_ReceiveToIdle_IT(int *u, uint8_t *buf, unsigned n)
{
    assert(level == GPIO_PIN_SET && length <= n);
    if (polling) {
        if (missing == tx[0] || missing == 3) return HAL_OK;
        if (tx[0] == 1) memcpy(buf, "\x01\x03\x04\x00\x6b\x01\xa1\x4b\xc7", 9);
        else memcpy(buf, "\x02\x03\x04\x00\x0c\xf4\x73\x0e\x15", 9);
        if (bad_crc == tx[0]) buf[8] ^= 1;
        HAL_UARTEx_RxEventCallback(u, 9);
        return HAL_OK;
    }
    if (setup_mode) {
        if (tx[1] == 6) {
            assert(!memcmp(tx, "\x01\x06\x00\x64\x00\x02\x49\xd4", 8));
            ++writes;
            if (setup_mode == 4) return HAL_OK;
            memcpy(buf, tx, 8);
            HAL_UARTEx_RxEventCallback(u, 8);
            return HAL_OK;
        }
        assert(tx[2] == 0); /* 光照改址流程不得探测温湿度数据寄存器 0x0300。 */
        if (tx[0] == 2 && setup_mode != 2) return HAL_OK;
        unsigned size = 5 + 2 * tx[5];
        memset(buf, 0, size);
        buf[0] = tx[0];
        buf[1] = 3;
        buf[2] = 2 * tx[5];
        buf[size - 3] = tx[0];
        if (tx[3] == 0x65) buf[size - 3] = setup_mode == 5 ? 4 : 3;
        if (tx[3] == 0x0c) {
            buf[size - 3] = setup_mode == 3 ? 1 : 0;
            if (setup_mode == 7) {
                size = 5;
                buf[1] = 0x83;
                buf[2] = 2;
            }
        }
        unsigned crc = modbus_crc(buf, size - 2);
        buf[size - 2] = crc;
        buf[size - 1] = crc >> 8;
        if (tx[3] == 0x0c && setup_mode == 6) buf[size - 1] ^= 1;
        HAL_UARTEx_RxEventCallback(u, size);
        return HAL_OK;
    }
    memcpy(buf, response, length);
    if (fail_rx) HAL_UART_ErrorCallback(u);
    else if (length) HAL_UARTEx_RxEventCallback(u, length);
    return HAL_OK;
}

int main(void)
{
    int16_t t;
    uint16_t h;
    uint32_t light;
    length = 9;
    memcpy(response, "\x01\x03\x04\xff\xfb\x03\xe8\xbb\x68", length);
    assert(rs485_read_th(1, &t, &h) == RS_OK && t == -5 && h == 1000);
    assert(!memcmp(tx, "\x01\x03\x03\x00\x00\x02\xc4\x4f", 8));
    memcpy(response, "\x02\x03\x04\x00\x0c\xf4\x73\x0e\x15", length);
    assert(rs485_read_light(2, &light) == RS_OK && light == 849011);
    assert(!memcmp(tx, "\x02\x03\x00\x02\x00\x02\x65\xf8", 8));
    assert(rs485_read_th(1, &t, &h) == RS_FRAME);
    response[8] ^= 1;
    assert(rs485_read_light(2, &light) == RS_CRC);
    memcpy(response, "\x02\x03\x04\x0b\xeb\xc2\x01\x2b\x83", length);
    assert(rs485_read_light(2, &light) == RS_RANGE && light == 849011);
    length = 5;
    memcpy(response, "\x01\x83\x02\xc0\xf1", length);
    assert(rs485_read_th(1, &t, &h) == RS_EXCEPTION);
    length = 0;
    tick = UINT32_MAX - 10;
    assert(rs485_read_th(1, &t, &h) == RS_TIMEOUT && level == GPIO_PIN_RESET);
    fail_rx = 1;
    assert(rs485_read_th(1, &t, &h) == RS_RX);
    fail_tx = 1;
    assert(rs485_read_th(1, &t, &h) == RS_TX && level == GPIO_PIN_RESET);
    assert(t == -5 && h == 1000);
    fail_tx = fail_rx = 0;
    setup_mode = 2;
    /* 改址前先模拟目标地址占用和疑似多设备应答，检查拒绝路径不会误写地址。 */
    assert(!strcmp(rs485_light_setup(0, 1), "target_busy"));
    assert(!strcmp(rs485_light_setup(1, 0), "verified"));
    setup_mode = 3;
    assert(!strcmp(rs485_light_setup(0, 1), "not_isolated"));
    setup_mode = 5;
    assert(!strcmp(rs485_light_setup(0, 1), "address_mismatch"));
    setup_mode = 6;
    assert(!strcmp(rs485_light_setup(0, 1), "not_isolated"));
    setup_mode = 7;
    assert(!strcmp(rs485_light_setup(0, 0), "probe_ok") && !writes);
    setup_mode = 1;
    assert(!strcmp(rs485_light_setup(0, 0), "probe_ok") && !writes);
    assert(!strcmp(rs485_light_setup(0, 1), "power_cycle") && writes == 1);
    setup_mode = 4;
    assert(!strcmp(rs485_light_setup(0, 1), "write_uncertain") && writes == 2);
    puts("PASS: USART6 Modbus requests, decoding, exceptions, errors and timeout");
    polling = 1;
    sensor_msg_t msg = {.lux = 123, .lux_valid = 1};
    rs485_poll(&msg, 0);
    assert(msg.rs_valid && msg.rs_lux_valid && msg.rs_temp_x10 == 107 &&
           msg.rs_humi_x10 == 417 && msg.rs_mlux == 849011);
    missing = 1;
    for (int i = 0; i < 3; ++i) rs485_poll(&msg, 0);
    assert(!msg.rs_valid && msg.rs_lux_valid && msg.rs_light_stats.ok == 4);
    assert(msg.rs_th_stats.failures == 3 && msg.rs_th_stats.timeout == 3);
    missing = 2;
    for (int i = 0; i < 3; ++i) rs485_poll(&msg, 0);
    assert(msg.rs_valid && !msg.rs_lux_valid && !msg.rs_th_stats.failures);
    assert(msg.rs_light_stats.failures == 3 && msg.rs_light_stats.timeout == 3);
    missing = 0;
    bad_crc = 1;
    rs485_poll(&msg, 0);
    assert(msg.rs_th_stats.crc == 1 && !msg.rs_valid && msg.rs_lux_valid);
    bad_crc = 2;
    rs485_poll(&msg, 0);
    assert(msg.rs_light_stats.crc == 1 && msg.rs_valid && !msg.rs_lux_valid);
    missing = 3;
    unsigned start = tick;
    rs485_poll(&msg, 0);
    assert(tick - start + 2 * 30 < 500 && !msg.rs_valid && !msg.rs_lux_valid);
    rs485_poll(&msg, 1);
    assert(msg.rs_light_stats.total == 10 && msg.rs_th_stats.total == 10);
    missing = bad_crc = 0;
    rs485_poll(&msg, 0);
    assert(msg.rs_valid && msg.rs_lux_valid && msg.lux_valid && msg.lux == 123);
    assert(msg.rs_light_stats.ok == 6 && msg.rs_th_stats.ok == 6);
    puts("PASS: both stations isolated through timeouts, CRC faults, pause and recovery");
}
