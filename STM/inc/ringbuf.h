
#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include "can_types.h"
#include "can.h"

#define RING_BUFFER_CAPACITY 32U
#define RING_BUFFER_MASK    (RING_BUFFER_CAPACITY - 1U)

#if ((RING_BUFFER_CAPACITY & RING_BUFFER_MASK) != 0U)
#error "Capacity must be a power of two"
#endif

typedef struct
{
    frame_t buffer[RING_BUFFER_CAPACITY];

    volatile uint32_t head;
    volatile uint32_t tail;

} RingBuffer_t;

void RingBuffer_Init(RingBuffer_t *rb);
bool RingBuffer_Push(RingBuffer_t *rb, const frame_t *frame);
bool RingBuffer_Pop(RingBuffer_t *rb, frame_t *frame);
uint32_t RingBuffer_Count(const RingBuffer_t *rb);
bool RingBuffer_IsFull(const RingBuffer_t *rb);
bool RingBuffer_IsEmpty(const RingBuffer_t *rb);

#endif
