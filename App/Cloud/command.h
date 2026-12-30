#ifndef CLOUD_COMMAND_H
#define CLOUD_COMMAND_H

#include <stdint.h>

#define CLOUD_COMMAND_MAX_PAYLOAD 160u

/* Network task only: enqueue from lwIP; execute at most one per poll. */
int command_enqueue(const char *payload, uint16_t length);
void command_step(uint8_t online);

#endif
