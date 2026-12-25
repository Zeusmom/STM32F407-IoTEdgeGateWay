/* Host simulation only. */
#include <stdint.h>
static struct { uint32_t KR, PR, RLR, SR; } watchdog;
#define IWDG (&watchdog)
