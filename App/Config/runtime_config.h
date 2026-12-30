#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include <stdint.h>

void runtime_config_init(void);
uint32_t runtime_config_interval_s(void);
void runtime_config_set_interval_s(uint32_t seconds);
void runtime_config_step(void);

#endif
