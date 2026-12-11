/**
  ******************************************************************************
  * @file    ota_crc32.c
  * @brief   OTA CRC32，多项式 0xEDB88320（与 zlib.crc32 一致）
  ******************************************************************************
  */
#include "ota_crc32.h"

uint32_t ota_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len)
{
    uint32_t i;
    uint8_t bit;

    if (data == 0)
    {
        return crc;
    }

    for (i = 0u; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (bit = 0u; bit < 8u; bit++)
        {
            if ((crc & 1u) != 0u)
            {
                crc = (crc >> 1) ^ 0xEDB88320u;
            }
            else
            {
                crc >>= 1;
            }
        }
    }
    return crc;
}

uint32_t ota_crc32_calc(const uint8_t *data, uint32_t len)
{
    return ota_crc32_update(0xFFFFFFFFu, data, len) ^ 0xFFFFFFFFu;
}
