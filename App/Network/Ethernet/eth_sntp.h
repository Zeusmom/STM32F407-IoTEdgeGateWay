#ifndef ETH_SNTP_H
#define ETH_SNTP_H

#include <stdint.h>

typedef struct
{
    uint32_t requests;
    uint32_t sent;
    uint32_t replies;
    uint32_t timeouts;
    uint32_t send_errors;
    uint32_t alloc_errors;
    uint32_t pbuf_frees;
} eth_sntp_stats_t;

/* 仅限网络任务：1 表示已校时，-1 表示本轮失败，0 表示暂无新结果。 */
int eth_sntp_step(uint8_t link_up);
void eth_sntp_get_stats(eth_sntp_stats_t *out);

#endif
