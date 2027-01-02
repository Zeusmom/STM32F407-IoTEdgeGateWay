/**
  ******************************************************************************
  * @file    app_ota_transport.h
  * @brief   固件分块接收、进度通知与最终应答接口
  *
  *  - 进度回调以字节计数，下载结果保留尚未执行最终异或的累计校验值。
  *  - 下载结束后由调用者决定最后一帧的应答状态，再清理连接与请求信息。
  ******************************************************************************
  */
#ifndef APP_OTA_TRANSPORT_H
#define APP_OTA_TRANSPORT_H

#include <stdint.h>

#define OTA_CHUNK_SIZE 4096u

typedef void (*ota_transport_progress_fn)(uint32_t received, uint32_t total);

/* 返回未做最终异或的 CRC。最后一块由调用者在整包校验、READY 落盘后应答；
 * 无论成功或失败，调用者最终都需调用 ota_transport_reset 释放连接。 */
int ota_transport_download(const char *host, uint16_t port, uint32_t size,
                           ota_transport_progress_fn progress, uint32_t *out_crc);
int ota_transport_send_ack(uint32_t seq, uint32_t next, uint32_t status);
int ota_transport_closed_or_error(void);
void ota_transport_reset(void);

#endif
