
#include "ringbuf.h"
#include "can.h"
#include <stddef.h>

#if defined(__GNUC__) && defined(__arm__)
#define RB_BARRIER() __asm volatile ("dmb" ::: "memory")
#elif defined(__GNUC__) || defined(__clang__)
#define RB_BARRIER() __asm volatile ("" ::: "memory")
#else
#error "Define an appropriate memory barrier for this toolchain"
#endif

void RingBuffer_Init(RingBuffer_t *rb)
{
    if (rb == NULL)
        return;

    rb->head = 0U;
    rb->tail = 0U;
}

bool RingBuffer_Push(RingBuffer_t *rb, const frame_t *frame)
{
    if ((rb == NULL) || (frame == NULL))
        return false;

    uint32_t head = rb->head;
    uint32_t tail = rb->tail;

    if ((uint32_t)(head - tail) >= RING_BUFFER_CAPACITY)
        return false;

    rb->buffer[head & RING_BUFFER_MASK] = *frame;

    RB_BARRIER();

    rb->head = head + 1U;

    return true;
}

bool RingBuffer_Pop(RingBuffer_t *rb, frame_t *frame)
{
    if ((rb == NULL) || (frame == NULL))
        return false;

    uint32_t tail = rb->tail;
    uint32_t head = rb->head;

    if (head == tail)
        return false;

    RB_BARRIER();

    *frame = rb->buffer[tail & RING_BUFFER_MASK];

    RB_BARRIER();

    rb->tail = tail + 1U;

    return true;
}

uint32_t RingBuffer_Count(const RingBuffer_t *rb)
{
    if (rb == NULL)
        return 0U;

    return (uint32_t)(rb->head - rb->tail);
}

bool RingBuffer_IsFull(const RingBuffer_t *rb)
{
    return RingBuffer_Count(rb) >= RING_BUFFER_CAPACITY;
}

bool RingBuffer_IsEmpty(const RingBuffer_t *rb)
{
    return RingBuffer_Count(rb) == 0U;
}
