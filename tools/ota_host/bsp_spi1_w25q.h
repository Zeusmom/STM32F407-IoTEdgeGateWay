#ifndef OTA_HOST_W25Q_H
#define OTA_HOST_W25Q_H

#include <stdint.h>

#define W25_OK 0u
#define W25_SECTOR_SIZE 4096u

uint8_t w25_read(uint32_t addr, uint8_t *buf, uint32_t len);
uint8_t w25_write(uint32_t addr, const uint8_t *buf, uint32_t len);
uint8_t w25_erase_sector(uint32_t addr);

#endif
