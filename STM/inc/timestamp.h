#ifndef TIMESTAMP_H
#define TIMESTAMP_H
#include <stdint.h>

void     timestamp_init(void);   /* start a free-running 1 MHz, 32-bit counter */
uint32_t timestamp_us(void);     /* microseconds since timestamp_init()        */

#endif