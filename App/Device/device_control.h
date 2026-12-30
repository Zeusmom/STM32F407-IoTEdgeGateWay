#ifndef DEVICE_CONTROL_H
#define DEVICE_CONTROL_H

#include <stdint.h>

void device_led_set(uint8_t on);
void device_led_toggle(void);
uint8_t device_led_on(void);
uint8_t device_beep_on(void);

/* 报警期间拒绝普通蜂鸣请求，返回 0；静音只由报警服务控制。 */
uint8_t device_beep_test(uint8_t on);
void device_beep_toggle(void);
void device_alarm_set(uint8_t active, uint8_t muted);

/* 按键任务每 10 毫秒推进一次蜂鸣时序。 */
void device_control_step(void);

#endif
