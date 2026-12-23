/**
  ******************************************************************************
  * @file    bsp_rs485.c
  * @brief   RS485 温湿度变送器（KTH2-R）Modbus RTU 主站实现
  *
  *  发送：PG6 拉高使能驱动器 -> HAL_UART_Transmit（内部已等 TC）-> PG6 拉低。
  *  接收：发送前先武装 HAL_UARTEx_ReceiveToIdle_IT，IDLE 中断一次性交付整帧，
  *        避免按字节轮询判 3.5 字符间隔时把响应截断/粘包。
  *  说明：RE 与 DE 并接在 PG6 上，发送期间接收器被关断，不会收到自身回波。
  ******************************************************************************
  */
#include "bsp_rs485.h"
#include "app_config.h"
#include "bsp_uart.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

/* 以太网启用后 PA2 被 ETH_MDIO 占用，板载 MAX485 的 USART2 不可用。
 * 待外接 MAX485 模块并改到 UART4(PC10/PC11) 后，把 huart2 换掉即可复用本驱动。 */
#if !APP_NET_ETH

/* 以太网版在 CubeMX 里禁用了 USART2（PA2 让位 ETH_MDIO），因此这里自建实例，
 * WiFi 版不再依赖 CubeMX 生成的 huart2 / MX_USART2_UART_Init / 中断服务函数。 */
UART_HandleTypeDef huart2;

static void rs485_uart2_hw_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART2_CLK_ENABLE();

    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;   /* PA2=TX(MAX485 DI) PA3=RX(RO) */
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);

    huart2.Instance          = USART2;
    huart2.Init.BaudRate     = 9600u;
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;
    huart2.Init.StopBits     = UART_STOPBITS_1;
    huart2.Init.Parity       = UART_PARITY_NONE;
    huart2.Init.Mode         = UART_MODE_TX_RX;
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&huart2);

    HAL_NVIC_SetPriority(USART2_IRQn, 6u, 0u);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}

/* USART2 中断入口（CubeMX 已不再生成本函数，放在这里保证随驱动一起裁剪） */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

#define RS485_DE_TX()   HAL_GPIO_WritePin(RS485_RE_GPIO_Port, RS485_RE_Pin, GPIO_PIN_SET)
#define RS485_DE_RX()   HAL_GPIO_WritePin(RS485_RE_GPIO_Port, RS485_RE_Pin, GPIO_PIN_RESET)

#define RS485_RX_BUF_SIZE   32u
#define RS485_TX_TIMEOUT_MS 50u
#define RS485_TC_TIMEOUT_MS 10u

/* 调试期打印原始收发帧（0=关闭，避免上线后刷屏） */
#define RS485_LOG_RAW       0

static uint8_t           s_rx_buf[RS485_RX_BUF_SIZE];
static volatile uint16_t s_rx_len;
static volatile uint8_t  s_rx_done;
static uint8_t           s_inited;

/* ============================ 内部工具 ================================ */

/* CRC16-Modbus：多项式 0xA001，初值 0xFFFF，低字节先发 */
static uint16_t crc16_modbus(const uint8_t *p, uint16_t n)
{
    uint16_t crc = 0xFFFFu;

    for (uint16_t i = 0; i < n; i++)
    {
        crc ^= p[i];
        for (uint8_t b = 0; b < 8u; b++)
        {
            if (crc & 0x0001u)
            {
                crc = (uint16_t)((crc >> 1) ^ 0xA001u);
            }
            else
            {
                crc >>= 1;
            }
        }
    }
    return crc;
}

/* 清掉上一帧残留并重新武装 IDLE 接收 */
static void rs485_arm_rx(void)
{
    s_rx_len  = 0;
    s_rx_done = 0;
    (void)HAL_UART_AbortReceive(&huart2);
    (void)HAL_UARTEx_ReceiveToIdle_IT(&huart2, s_rx_buf, sizeof(s_rx_buf));
}

#if RS485_LOG_RAW
static void rs485_log_hex(const char *tag, const uint8_t *p, uint16_t n)
{
    char line[96];
    int  pos = 0;

    pos += snprintf(line + pos, sizeof(line) - (size_t)pos, "[RS485] %s(%u):", tag, (unsigned)n);
    for (uint16_t i = 0; i < n && pos < (int)sizeof(line) - 4; i++)
    {
        pos += snprintf(line + pos, sizeof(line) - (size_t)pos, " %02X", p[i]);
    }
    (void)snprintf(line + pos, sizeof(line) - (size_t)pos, "\r\n");
    log_printf("%s", line);
}
#endif

/* ============================ 对外接口 ================================ */

int rs485_init(uint32_t baud)
{
    (void)baud;   /* 波特率固定 9600（KTH2-R 出厂默认），这里只做状态复位 */

    static uint8_t s_hw_ready = 0u;
    if (!s_hw_ready)
    {
        rs485_uart2_hw_init();
        s_hw_ready = 1u;
    }

    RS485_DE_RX();
    s_inited = 0;
    rs485_arm_rx();
    s_inited = 1;
    return 0;
}

int rs485_read_th(uint8_t addr, int16_t *temp_x10, uint16_t *humi_x10,
                  uint32_t timeout_ms)
{
    uint8_t  req[8];
    uint16_t crc;
    uint32_t start;

    if (temp_x10 == NULL || humi_x10 == NULL)
    {
        return -6;
    }
    if (!s_inited)
    {
        (void)rs485_init(9600u);
    }

    /* 组 03 请求帧：从站地址 / 功能码 / 起始寄存器 / 数量 / CRC */
    req[0] = addr;
    req[1] = 0x03u;
    req[2] = (uint8_t)(RS485_REG_TEMP >> 8);
    req[3] = (uint8_t)(RS485_REG_TEMP & 0xFFu);
    req[4] = 0x00u;
    req[5] = (uint8_t)RS485_REG_COUNT;
    crc    = crc16_modbus(req, 6);
    req[6] = (uint8_t)(crc & 0xFFu);
    req[7] = (uint8_t)(crc >> 8);

    /* 先武装接收再发送：DE 拉低后立刻就能收到从站应答，不会漏掉首字节 */
    rs485_arm_rx();

#if RS485_LOG_RAW
    rs485_log_hex("TX", req, sizeof(req));
#endif

    RS485_DE_TX();
    if (HAL_UART_Transmit(&huart2, req, sizeof(req), RS485_TX_TIMEOUT_MS) != HAL_OK)
    {
        RS485_DE_RX();
        return -1;
    }

    /* HAL_UART_Transmit 返回时最后一个字节已移出（内部等 TC），
     * 这里再兜底等一次 TC，确保切回接收前总线上的停止位完整。 */
    start = HAL_GetTick();
    while (__HAL_UART_GET_FLAG(&huart2, UART_FLAG_TC) == RESET)
    {
        if ((HAL_GetTick() - start) > RS485_TC_TIMEOUT_MS)
        {
            break;
        }
    }
    RS485_DE_RX();

    /* 等 IDLE 中断交付整帧（vTaskDelay 让出 CPU，不堵 GUI/上云任务） */
    start = (uint32_t)xTaskGetTickCount();
    while (s_rx_done == 0u)
    {
        if (((uint32_t)xTaskGetTickCount() - start) >= pdMS_TO_TICKS(timeout_ms))
        {
            (void)HAL_UART_AbortReceive(&huart2);
            return -2;
        }
        vTaskDelay(1);
    }

#if RS485_LOG_RAW
    rs485_log_hex("RX", s_rx_buf, s_rx_len);
#endif

    /* 解析应答：addr / 03 / 字节数(4) / 温度H L / 湿度H L / CRC L H */
    uint16_t n = s_rx_len;
    if (n < 5u || s_rx_buf[0] != addr || s_rx_buf[1] != 0x03u)
    {
        if (n >= 2u && s_rx_buf[0] == addr && (s_rx_buf[1] & 0x80u))
        {
            return -5;   /* 从站异常应答 */
        }
        return -3;
    }

    uint8_t bytes = s_rx_buf[2];
    if (bytes != 4u || n < (uint16_t)(3u + bytes + 2u))
    {
        return -3;
    }

    uint16_t rx_crc = (uint16_t)s_rx_buf[3u + bytes] |
                      ((uint16_t)s_rx_buf[4u + bytes] << 8);
    if (crc16_modbus(s_rx_buf, (uint16_t)(3u + bytes)) != rx_crc)
    {
        return -4;
    }

    /* 大端：温度有符号（-20~70C），湿度无符号 */
    *temp_x10 = (int16_t)(((uint16_t)s_rx_buf[3] << 8) | (uint16_t)s_rx_buf[4]);
    *humi_x10 = (uint16_t)(((uint16_t)s_rx_buf[5] << 8) | (uint16_t)s_rx_buf[6]);
    return 0;
}

/* ============================ HAL 回调 ================================ */
/* IDLE 事件交付整帧长度；此处只记录，不重新武装（下一拍读取前统一 re-arm） */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart->Instance == USART2)
    {
        if (Size > RS485_RX_BUF_SIZE)
        {
            Size = RS485_RX_BUF_SIZE;
        }
        s_rx_len  = Size;
        s_rx_done = 1u;
    }
}
#endif /* !APP_NET_ETH */
