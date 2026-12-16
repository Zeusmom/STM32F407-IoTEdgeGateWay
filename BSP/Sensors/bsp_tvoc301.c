/**
  ******************************************************************************
  * @file    bsp_tvoc301.c
  * @brief   TVOC-301 空气质量模块驱动（USART3 中断接收 + 环形缓冲 + 9 字节拼帧）
  *
  *  单生产者/单消费者模型：环形缓冲的 head 只由 ISR 写，tail 只由任务写，
  *  因此不需要关中断保护。传感器任务每拍调用 tvoc301_read() 取最新帧。
  ******************************************************************************
  */
#include "bsp_tvoc301.h"
#include "main.h"
#include "stm32f4xx_hal.h"

#if TVOC301_ENABLED

extern UART_HandleTypeDef huart3;

#define TVOC301_RING_SIZE    256u

/* --------------- UART 接收环形缓冲（ISR 写，任务读） --------------- */
static volatile uint8_t  s_ring[TVOC301_RING_SIZE];
static volatile uint16_t s_head;
static volatile uint16_t s_tail;
static uint8_t           s_rx_byte;

/* -------------------------- 拼帧状态机 ----------------------------- */
#define TVOC301_FRAME_LEN    9u

static uint8_t           s_buf[TVOC301_FRAME_LEN];
static uint8_t           s_idx;
static uint8_t           s_phase;        /* 0=找 0x2C，1=找 0xE4，2=收 payload */

static volatile uint32_t s_ok_cnt;
static volatile uint32_t s_err_cnt;

static void parser_reset(void)
{
    s_idx   = 0u;
    s_phase = 0u;
}

int tvoc301_init(void)
{
    s_head = 0u;
    s_tail = 0u;
    parser_reset();
    s_ok_cnt  = 0u;
    s_err_cnt = 0u;

    if (HAL_UART_Receive_IT(&huart3, &s_rx_byte, 1u) != HAL_OK)
    {
        return -1;
    }
    return 0;
}

void tvoc301_rx_isr(void)
{
    uint16_t next = (uint16_t)((s_head + 1u) % TVOC301_RING_SIZE);
    if (next != s_tail)                 /* 缓冲满则丢弃本字节，不阻塞中断 */
    {
        s_ring[s_head] = s_rx_byte;
        s_head = next;
    }
    (void)HAL_UART_Receive_IT(&huart3, &s_rx_byte, 1u);
}

void tvoc301_error_isr(void)
{
    (void)HAL_UART_AbortReceive(&huart3);
    (void)HAL_UART_Receive_IT(&huart3, &s_rx_byte, 1u);
    parser_reset();
}

static uint8_t frame_decode(const uint8_t *f, tvoc301_data_t *out)
{
    uint16_t sum = 0u;
    uint8_t  i;

    for (i = 0u; i < (TVOC301_FRAME_LEN - 1u); i++)
    {
        sum = (uint16_t)(sum + f[i]);
    }
    if ((uint8_t)sum != f[TVOC301_FRAME_LEN - 1u])
    {
        s_err_cnt++;
        return 0u;
    }

    out->tvoc    = (uint16_t)(((uint16_t)f[2] << 8) | f[3]);
    out->hcho    = (uint16_t)(((uint16_t)f[4] << 8) | f[5]);
    out->eco2    = (uint16_t)(((uint16_t)f[6] << 8) | f[7]);
    out->tick_ms = HAL_GetTick();
    s_ok_cnt++;
    return 1u;
}

uint8_t tvoc301_read(tvoc301_data_t *out)
{
    uint8_t got = 0u;

    if (out == NULL)
    {
        return 0u;
    }

    while (s_tail != s_head)
    {
        uint8_t b = s_ring[s_tail];
        s_tail = (uint16_t)((s_tail + 1u) % TVOC301_RING_SIZE);

        switch (s_phase)
        {
            case 0u:                              /* 等帧头 0x2C */
                if (b == 0x2Cu)
                {
                    s_buf[0] = b;
                    s_idx    = 1u;
                    s_phase  = 1u;
                }
                break;

            case 1u:                              /* 等固定字节 0xE4 */
                if (b == 0xE4u)
                {
                    s_buf[1] = b;
                    s_idx    = 2u;
                    s_phase  = 2u;
                }
                else if (b == 0x2Cu)
                {
                    s_buf[0] = b;                 /* 连续 0x2C：保留为新的帧头 */
                    s_idx    = 1u;
                }
                else
                {
                    parser_reset();
                    s_err_cnt++;
                }
                break;

            default:                              /* 收 payload */
                s_buf[s_idx++] = b;
                if (s_idx >= TVOC301_FRAME_LEN)
                {
                    got = frame_decode(s_buf, out);
                    parser_reset();
                }
                break;
        }
    }
    return got;
}

uint32_t tvoc301_ok_cnt(void)
{
    return s_ok_cnt;
}

uint32_t tvoc301_err_cnt(void)
{
    return s_err_cnt;
}

#endif /* TVOC301_ENABLED */
