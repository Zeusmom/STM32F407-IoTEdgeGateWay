#ifndef OTA_HOST_IP4_ADDR_H
#define OTA_HOST_IP4_ADDR_H

#include <stdint.h>
typedef struct { uint32_t addr; } ip4_addr_t;
int ip4addr_aton(const char *text, ip4_addr_t *addr);

#endif
