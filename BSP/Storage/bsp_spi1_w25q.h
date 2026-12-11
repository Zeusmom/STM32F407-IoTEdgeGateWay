/**
  ******************************************************************************
  * @file    bsp_spi1_w25q.h
  * @brief   W25Q128 SPI Flash 驱动（SPI1: PB3/PB4/PB5，软件片选 PG8）
  *
  *  容量 16MB（256 扇区/块? 实际：4096 个 4KB 扇区，256 个 64KB 块）
  *  - 页大小 256B，页编程禁止跨页
  *  - 扇区擦除 4KB（0x20），块擦除 64KB（0xD8）
  *  - JEDEC ID = EF 40 18
  ******************************************************************************
  */
#ifndef BSP_SPI1_W25Q_H
#define BSP_SPI1_W25Q_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define W25_PAGE_SIZE        256u
#define W25_SECTOR_SIZE      4096u
#define W25_BLOCK_SIZE       65536u
#define W25_TOTAL_SIZE       (16u * 1024u * 1024u)   /* 16MB */

#define W25_OK               0u
#define W25_ERR_TIMEOUT      1u   /* 状态寄存器 BUSY 超时 */
#define W25_ERR_PARAM        2u

uint8_t w25_init(void);                            /* 拉高 CS、复位总片选状态 */
uint8_t w25_read_jedec_id(uint8_t id[3]);          /* 读 JEDEC ID（应 EF 40 18） */
uint8_t w25_read(uint32_t addr, uint8_t *buf, uint32_t len);        /* 任意长度读（0x03） */
uint8_t w25_write(uint32_t addr, const uint8_t *buf, uint32_t len); /* 页编程，自动跨页拆分（写入前需保证已擦除） */
uint8_t w25_erase_sector(uint32_t addr);           /* 4KB 扇区擦除（地址对齐到扇区边界即可，内部自动对齐） */
uint8_t w25_read_status1(void);                    /* 状态寄存器 1 */

#ifdef __cplusplus
}
#endif

#endif /* BSP_SPI1_W25Q_H */
