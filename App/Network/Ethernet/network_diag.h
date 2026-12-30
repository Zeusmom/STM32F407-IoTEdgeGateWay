#ifndef NETWORK_DIAG_H
#define NETWORK_DIAG_H

#include <stdint.h>

void network_diag_step(uint32_t now, uint8_t online, int sync_result);

#endif
