/**
  ******************************************************************************
  * @file    bsp_iwdg.c
  * @brief   独立看门狗 IWDG 寄存器实现
  ******************************************************************************
  */
#include "bsp_iwdg.h"
#include "main.h"

static volatile uint32_t s_feed_cnt = 0u;

void bsp_iwdg_init(void)
{
    IWDG->KR  = 0xCCCCu;   /* 启动 IWDG */
    IWDG->KR  = 0x5555u;   /* 允许写 PR / RLR */
    IWDG->PR  = 4u;        /* LSI / 64 = 500Hz */
    IWDG->RLR = 4000u;     /* 4000 / 500 = 8s */
    while (IWDG->SR != 0u)
    {
        /* 等待 PVU / RVU 更新完成 */
    }
    IWDG->KR = 0xAAAAu;    /* 首次喂狗 */
    s_feed_cnt = 0u;
}

void bsp_iwdg_refresh(void)
{
    IWDG->KR = 0xAAAAu;
    s_feed_cnt++;
}

uint32_t bsp_iwdg_feed_count(void)
{
    return s_feed_cnt;
}
