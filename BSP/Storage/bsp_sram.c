/**
  ******************************************************************************
  * @file    bsp_sram.c
  * @brief   外部 SRAM 走马灯自检实现
  *
  *  3 轮全 1MB 写读比对（每轮覆盖 512K 个 16bit 单元）：
  *    1) 棋盘 0x55AA 全填 → 读回
  *    2) 棋盘 0xAA55 全填 → 读回（互补位翻转检测）
  *    3) 地址敏感数据 (i*2+1) → 读回（地址线粘连/短路检测）
  *  全程 ~1.2s（一次性，上电自检阶段执行）。失败时返回首个失配地址。
  ******************************************************************************
  */
#include "bsp_sram.h"

static volatile uint16_t *s_mem = (volatile uint16_t *)SRAM_BASE_ADDR;

static uint16_t pat_55aa(uint32_t idx) { (void)idx; return 0x55AAu; }
static uint16_t pat_aa55(uint32_t idx) { (void)idx; return 0xAA55u; }
static uint16_t pat_addr(uint32_t idx) { return (uint16_t)(idx * 2u + 1u); }

/* 三轮测试都会覆盖原内容，只能在其他模块开始使用这块内存前运行。 */
uint8_t sram_selftest(uint32_t *fail_addr)
{
    static const uint16_t (*const pats[])(uint32_t) = {pat_55aa, pat_aa55, pat_addr};

    if (fail_addr != NULL)
    {
        *fail_addr = SRAM_BASE_ADDR;
    }

    for (uint32_t p = 0; p < sizeof(pats) / sizeof(pats[0]); p++)
    {
        for (uint32_t i = 0; i < SRAM_HALFWORDS; i++)
        {
            s_mem[i] = pats[p](i);
        }
        for (uint32_t i = 0; i < SRAM_HALFWORDS; i++)
        {
            if (s_mem[i] != pats[p](i))
            {
                if (fail_addr != NULL)
                {
                    *fail_addr = SRAM_BASE_ADDR + i * 2u;
                }
                return 1;
            }
        }
    }
    return 0;
}
