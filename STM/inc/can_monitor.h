#ifndef CAN_MONITOR_H
#define CAN_MONITOR_H
#include <stdbool.h>
#include <stdint.h>
#include "can_types.h"

extern volatile uint8_t g_monitor_step;   /* last step reached, for GDB */

status can_monitor_start(bool silent);

#endif