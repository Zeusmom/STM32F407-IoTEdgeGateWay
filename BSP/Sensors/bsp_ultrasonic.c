/**
  ******************************************************************************
  * @file    bsp_ultrasonic.c
  * @brief   HC-SR04 驱动：TIM2_CH3 双边沿输入捕获，带无回波超时恢复
  ******************************************************************************
  */
#include "bsp_ultrasonic.h"
#include "main.h"
#include "stm32f4xx.h"

extern TIM_HandleTypeDef htim2;

#define DWT_CYCLES_PER_US   (SystemCoreClock / 1000000u)
#define US_MAX_CM           400u
#define US_TIMEOUT_US       (US_MAX_CM * 58u + 1000u)  /* 24.2ms */

static volatile uint8_t  s_busy;
static volatile uint8_t  s_done;
static volatile uint8_t  s_valid;
static volatile uint8_t  s_rising;
static volatile uint32_t s_trigger_cnt;
static volatile uint32_t s_rising_cnt;
static volatile uint16_t s_result_cm;

static void delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t cycles = us * DWT_CYCLES_PER_US;
    while ((uint32_t)(DWT->CYCCNT - start) < cycles)
    {
    }
}

void ultrasonic_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    HAL_GPIO_WritePin(US_TRIG_GPIO_Port, US_TRIG_Pin, GPIO_PIN_RESET);
    s_busy = 0u;
    s_done = 0u;
    s_valid = 0u;
    s_rising = 0u;
    s_result_cm = 0u;

    __HAL_TIM_CLEAR_FLAG(&htim2, TIM_FLAG_CC3);
    (void)HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_3);
}

int ultrasonic_start(void)
{
    uint32_t now = TIM2->CNT;

    if (s_busy)
    {
        if ((uint32_t)(now - s_trigger_cnt) <= US_TIMEOUT_US)
        {
            return -1;
        }
        /* 上次无回波：丢弃残局，允许本轮重新触发 */
        s_busy = 0u;
        s_rising = 0u;
    }

    s_done = 0u;
    s_valid = 0u;
    s_rising = 0u;
    s_trigger_cnt = now;
    s_busy = 1u;
    __HAL_TIM_CLEAR_FLAG(&htim2, TIM_FLAG_CC3);

    HAL_GPIO_WritePin(US_TRIG_GPIO_Port, US_TRIG_Pin, GPIO_PIN_SET);
    delay_us(10u);
    HAL_GPIO_WritePin(US_TRIG_GPIO_Port, US_TRIG_Pin, GPIO_PIN_RESET);
    return 0;
}

void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
    uint32_t capture;

    if ((htim->Instance != TIM2) || (htim->Channel != HAL_TIM_ACTIVE_CHANNEL_3) || !s_busy)
    {
        return;
    }

    capture = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_3);
    if ((US_ECHO_GPIO_Port->IDR & US_ECHO_Pin) != 0u)
    {
        s_rising_cnt = capture;
        s_rising = 1u;
        return;
    }

    if (s_rising)
    {
        uint32_t width_us = capture - s_rising_cnt;
        uint32_t cm = width_us / 58u;

        if ((width_us > 0u) && (width_us <= US_TIMEOUT_US) && (cm <= US_MAX_CM))
        {
            s_result_cm = (uint16_t)cm;
            s_valid = 1u;
        }
        else
        {
            s_valid = 0u;
        }
        s_done = 1u;
        s_busy = 0u;
        s_rising = 0u;
    }
}

uint8_t ultrasonic_get_cm(uint16_t *out_cm)
{
    uint8_t valid;
    uint16_t result = 0u;

    if (!s_done)
    {
        return 0u;
    }

    valid = s_valid;
    if (valid)
    {
        result = s_result_cm;
    }
    s_done = 0u;

    if (valid && (out_cm != NULL))
    {
        *out_cm = result;
    }
    return valid;
}
