#ifndef CLOUD_TELEMETRY_H
#define CLOUD_TELEMETRY_H

#include <stdint.h>

void telemetry_step(uint32_t now, uint8_t online);
int telemetry_has_timed_out(uint32_t now);
/* 本次 MQTT 会话中，实时上报至少收到一次 PUBACK。 */
int telemetry_live_acked(void);

#endif
