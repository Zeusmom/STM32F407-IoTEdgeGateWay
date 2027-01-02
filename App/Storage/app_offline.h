/**
  ******************************************************************************
  * @file    app_offline.h
  * @brief   外部闪存中的断网缓存与顺序补传接口
  *
  *  - 启动时扫描记录恢复队列，新增报文按固定大小的槽位依次写入。
  *  - 读取队首与确认移除分开进行，网络任务收到发布确认后才推进读指针。
  ******************************************************************************
  */
#ifndef APP_OFFLINE_H
#define APP_OFFLINE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* 上电扫描 W25Q，重建读写指针与待补传数量（仅网络任务调用） */
void offline_cache_init(void);
uint32_t offline_cache_capacity(void);

/* 追加一条 JSON：0=成功；-1=参数/硬件错误；-2=缓存已满（丢弃新数据） */
int offline_cache_push(const char *json, int len);

/* 读取最老一条待补传记录：1=有数据；0=未找到；-1=参数、容量或存储操作异常 */
int offline_cache_peek(char *out, int cap, int *out_len, uint32_t *seq);

/* 补传成功后调用：把最老记录标记为已发送并推进读指针 */
int offline_cache_pop(void);

uint32_t offline_cache_count(void);    /* 待补传条数 */
uint32_t offline_cache_dropped(void);  /* 因缓存满丢弃的条数 */

#ifdef __cplusplus
}
#endif

#endif /* APP_OFFLINE_H */
