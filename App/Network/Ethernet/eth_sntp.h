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

/* Network task only. 1 = RTC updated, -1 = round failed, 0 = no new result. */
int eth_sntp_step(uint8_t link_up);
void eth_sntp_get_stats(eth_sntp_stats_t *out);

#endif
