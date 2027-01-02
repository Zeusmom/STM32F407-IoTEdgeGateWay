/**
  ******************************************************************************
  * @file    bsp_rs485.c
  * @brief   外接 MAX3485 的半双工通信与两类变送器协议解析
  *
  *  - USART6 使用 9600 波特率、八位数据、无校验和一位停止位，PC2、PC3 控制方向。
  *  - 采集任务串行发起请求，中断只记录接收长度或错误，任务负责验帧和量程检查。
  *  - 光照改址要求物理隔离设备；只读探测无法证明总线上仅有一个从站。
  ******************************************************************************
  */
#include "bsp_rs485.h"
#include "app_config.h"
#if SENSOR_EN_RS485
#include "main.h"
#include "bsp_log.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

extern UART_HandleTypeDef huart6;

/* 正常双寄存器应答为 9 字节，多留空间以识别帧尾多出的异常字节。 */
static uint8_t reply[16];
static volatile uint16_t received;
static volatile uint8_t rx_error;

/* 接收完成和出错回调只更新标志，校验及寄存器解析留给发起请求的采集任务。 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *uart, uint16_t size)
{
    if (uart == &huart6) received = size;
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart6) rx_error = 1u;
}

static uint16_t modbus_crc(const uint8_t *data, unsigned count)
{
    uint16_t crc = 0xffffu;
    while (count--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xa001u : 0u);
    }
    return crc;
}

static uint16_t be16(const uint8_t *p)
{
    return ((uint16_t)p[0] << 8) | p[1];
}

/* PC2 控制发送使能，PC3 控制低有效的接收使能。一次写寄存器同步切换两脚。 */
static void direction(GPIO_PinState tx)
{
    HAL_GPIO_WritePin(GPIOC, RS485_DE_Pin | RS485_RE_Pin, tx);
}

static rs_result_t exchange(uint8_t addr, uint8_t function, uint16_t reg, uint16_t value)
{
    uint8_t request[8] = {addr, function, (uint8_t)(reg >> 8), (uint8_t)reg,
                          (uint8_t)(value >> 8), (uint8_t)value};
    /* 寄存器地址和数据按高字节在前编码，帧尾校验值则先发送低字节。 */
    uint16_t crc = modbus_crc(request, 6);
    request[6] = (uint8_t)crc;
    request[7] = (uint8_t)(crc >> 8);

    /* 在 9600 波特率、每字符十位的配置下，帧间至少空闲 3.5 个字符，约 3.65 毫秒。 */
    vTaskDelay(pdMS_TO_TICKS(5u) + 1u);
    direction(GPIO_PIN_SET);
    /* 阻塞发送会等到发送完成标志置位，确保最后一个停止位发完再切换方向。 */
    if (HAL_UART_Transmit(&huart6, request, sizeof request, 30u) != HAL_OK) {
        direction(GPIO_PIN_RESET);
        return RS_TX;
    }
    received = 0;
    rx_error = 0;
    __HAL_UART_CLEAR_OREFLAG(&huart6);
    /* 先准备好空闲中断接收再切回收听，缩短方向切换时可能漏收首字节的窗口。 */
    HAL_StatusTypeDef status = HAL_UARTEx_ReceiveToIdle_IT(&huart6, reply, sizeof reply);
    direction(GPIO_PIN_RESET);
    if (status != HAL_OK) {
        HAL_UART_AbortReceive(&huart6);
        return RS_RX;
    }

    TickType_t start = xTaskGetTickCount();
    while (!received && !rx_error &&
           xTaskGetTickCount() - start < pdMS_TO_TICKS(RS485_TIMEOUT_MS))
        vTaskDelay(1u);

    /* 停止本轮接收后再检查长度和内容，避免迟到的数据影响下一次请求。 */
    HAL_UART_AbortReceive(&huart6);
    uint16_t n = received;
    if (rx_error) return RS_RX;
    if (!n) return RS_TIMEOUT;
    if (n < 5 || n > sizeof reply || reply[0] != addr) return RS_FRAME;
    if (modbus_crc(reply, n) != 0) return RS_CRC;
    if (n == 5 && reply[1] == (function | 0x80u)) return RS_EXCEPTION;
    /* 写单寄存器要求逐字节回显原请求；读寄存器还要核对响应中的数据字节数。 */
    if (function == 6)
        return n == sizeof request && !memcmp(request, reply, n) ? RS_OK : RS_FRAME;
    return n == 5u + value * 2u && reply[1] == 3 && reply[2] == value * 2u ? RS_OK : RS_FRAME;
}

static rs_result_t read_pair(uint8_t addr, uint16_t reg, uint16_t *hi, uint16_t *lo)
{
    rs_result_t result = exchange(addr, 3, reg, 2);
    if (result != RS_OK) return result;
    *hi = be16(reply + 3);
    *lo = be16(reply + 5);
    return RS_OK;
}

rs_result_t rs485_read_th(uint8_t address, int16_t *temp_x10, uint16_t *humi_x10)
{
    uint16_t t, h;
    rs_result_t result = read_pair(address, 0x0300, &t, &h);
    if (result != RS_OK) return result;
    /* 温度寄存器是有符号数，按十六位有符号整数解释后才能判断负温是否越界。 */
    if ((int16_t)t < -400 || (int16_t)t > 850 || h > 1000u) return RS_RANGE;
    *temp_x10 = (int16_t)t;
    *humi_x10 = h;
    return RS_OK;
}

rs_result_t rs485_read_light(uint8_t address, uint32_t *millilux)
{
    uint16_t hi, lo;
    rs_result_t result = read_pair(address, 0x0002, &hi, &lo);
    if (result != RS_OK) return result;
    /* 光照由两个寄存器拼成，高字在前；先扩展到三十二位再左移，保留毫勒克斯精度。 */
    uint32_t value = ((uint32_t)hi << 16) | lo;
    if (value > 200000000u) return RS_RANGE;
    *millilux = value;
    return RS_OK;
}

const char *rs485_light_setup(uint8_t verify, uint8_t write)
{
    /* 只有目标地址未应答才继续探测；校验错误或异常响应均不能证明地址空闲。 */
    if (RS485_LUX_ADDR != 2 || RS485_TH_ADDR != 1) return "rejected";
    if (!verify && exchange(2, 3, 2, 2) != RS_TIMEOUT) return "target_busy";
    uint8_t addr = verify ? 2 : 1;
    rs_result_t r = exchange(addr, 3, 0x64, 1);
    if (r == RS_TIMEOUT) return "no_reply";
    if (r != RS_OK || be16(reply + 3) != addr) return "address_mismatch";
    uint32_t mlux;
    if (rs485_read_light(addr, &mlux) != RS_OK) return "light_invalid";
    if (verify) return "verified";
    /* 0x0300 超出光照设备的寄存器范围，该地址有应答也无法判定设备是 KTH2-R。
     * 因此分别检查光照设备的波特率选择值和温湿度设备的地址寄存器。 */
    r = exchange(1, 3, 0x65, 1);
    LOG_INFO("[485] L30 mlux=%lu reg=0065 result=%d value=%d\r\n",
             (unsigned long)mlux, (int)r, r == RS_OK ? (int)be16(reply + 3) : -1);
    if (r != RS_OK || be16(reply + 3) != 3u) return "address_mismatch";
    r = exchange(1, 3, 0x000c, 1);
    LOG_INFO("[485] reg=000C result=%d value=%d\r\n",
             (int)r, r == RS_OK ? (int)be16(reply + 3) : -1);
    /* 保留寄存器可能读回零。只允许零值、无应答或表示地址非法的异常码 02；
     * 若收到格式错误或校验失败的应答，仍须阻止写入。 */
    if (r != RS_TIMEOUT && !(r == RS_EXCEPTION && reply[2] == 2) &&
        !(r == RS_OK && be16(reply + 3) == 0)) return "not_isolated";
    if (!write) return "probe_ok";
    /* 写入后即使没有收到正确回显，设备也可能已改址。返回不确定状态，禁止自动重写。 */
    r = exchange(1, 6, 0x64, 2);
    if (r == RS_EXCEPTION) return "write_rejected";
    return r == RS_OK ? "power_cycle" : "write_uncertain";
}
#endif
