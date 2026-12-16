/**
  ******************************************************************************
  * @file    bsp_guva_s12sd.c
  * @brief   GUVA-S12SD 紫外线传感器驱动（ADC1 轮询）
  *
  *  换算链：ADC 码值(12bit) -> 引脚电压 mV -> UV 指数（100mV/指数）。
  *  全程整数运算，不依赖浮点 printf。
  *  只被传感器任务调用，无并发访问。
  ******************************************************************************
  */
#include "bsp_guva_s12sd.h"
#include "main.h"
#include "stm32f4xx_hal.h"

extern ADC_HandleTypeDef hadc1;

#define GUVA_SAMPLES      8u
#define GUVA_VREF_MV      3300u
#define GUVA_ADC_FULL     4095u
#define GUVA_TIMEOUT_MS   10u

int guva_read(uint16_t *uv_x10, uint16_t *mv)
{
    uint32_t sum = 0u;
    uint32_t i;

    for (i = 0u; i < GUVA_SAMPLES; i++)
    {
        if (HAL_ADC_Start(&hadc1) != HAL_OK)
        {
            return -1;
        }
        if (HAL_ADC_PollForConversion(&hadc1, GUVA_TIMEOUT_MS) != HAL_OK)
        {
            (void)HAL_ADC_Stop(&hadc1);
            return -1;
        }
        sum += HAL_ADC_GetValue(&hadc1);
    }
    (void)HAL_ADC_Stop(&hadc1);

    uint32_t code = sum / GUVA_SAMPLES;
    uint32_t millivolt = (code * GUVA_VREF_MV) / GUVA_ADC_FULL;

    if (mv != NULL)
    {
        *mv = (uint16_t)millivolt;
    }
    if (uv_x10 != NULL)
    {
        *uv_x10 = (uint16_t)((millivolt + 5u) / 10u);   /* 四舍五入，避免暗电流全被截成 0 */
    }
    return 0;
}
