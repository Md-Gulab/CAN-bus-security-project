#include "ring_buffer.h"

#include <stddef.h>
#include <string.h>

/*
 * Publish/consume ordering for the SPSC producer-consumer arrangement.
 * GCC/Clang ARM builds get a Cortex-M DMB instruction.
 * Other toolchains get a compiler memory barrier; replace this macro with
 * the appropriate hardware/compiler barrier if your platform requires one.
 */
#ifndef RB_MEMORY_BARRIER
    #if defined(__GNUC__) && defined(__arm__)
        #define RB_MEMORY_BARRIER() __asm volatile ("dmb" ::: "memory")
    #elif defined(__GNUC__) || defined(__clang__)
        #define RB_MEMORY_BARRIER() __asm volatile ("" ::: "memory")
    #else
        #define RB_MEMORY_BARRIER() do { } while (0)
    #endif
#endif

#define RB_INDEX(counter) ((counter) & (RING_BUFFER_CAPACITY - 1U))

status RingBuffer_Init(RingBuffer_t *rb)
{
    if (rb == NULL)
    {
        return INVALID_PARAM;
    }

    rb->head = 0U;
    rb->tail = 0U;

    return OK ;
}

status RingBuffer_Push(RingBuffer_t *rb, const uint8_t *frame)
{
    uint32_t head;
    uint32_t tail;

    if ((rb == NULL) || (frame == NULL))
    {
        return INVALID_PARAM;
    }

    // Producer owns head; tail is updated by the consumer
    head = rb->head;
    tail = rb->tail;

    // Unsigned subtraction remains valid when the counters wrap around
    if ((uint32_t)(head - tail) >= RING_BUFFER_CAPACITY)
    {
        return BUFFER_FULL; // Full: do not overwrite unread data
    }

    memcpy(rb->data[RB_INDEX(head)], frame, FRAME_SIZE);

    // Ensure frame bytes are written before the new head is published
    RB_MEMORY_BARRIER();
    rb->head = head + 1U;

    return BUFFER_PUSH_OK;
}

status RingBuffer_Pop(RingBuffer_t *rb, uint8_t *frame)
{
    uint32_t head;
    uint32_t tail;

    if ((rb == NULL) || (frame == NULL))
    {
        return INVALID_PARAM;
    }

    // Consumer owns tail; head is updated by the producer
    tail = rb->tail;
    head = rb->head;

    if (head == tail)
    {
        return BUFFER_EMPTY; // Empty
    }

    // Observe the published head before reading the corresponding frame
    RB_MEMORY_BARRIER();
    memcpy(frame, rb->data[RB_INDEX(tail)], FRAME_SIZE);

    // Ensure the read is complete before making this slot reusable
    RB_MEMORY_BARRIER();
    rb->tail = tail + 1U;

    return BUFFER_POP_OK;
}

uint32_t RingBuffer_Count(const RingBuffer_t *rb)
{
    uint32_t head;
    uint32_t tail;

    if (rb == NULL)
    {
        return 0U;
    }

    head = rb->head;
    tail = rb->tail;

    return (uint32_t)(head - tail);
}

bool RingBuffer_IsFull(const RingBuffer_t *rb)
{
    return (RingBuffer_Count(rb) >= RING_BUFFER_CAPACITY);
}

bool RingBuffer_IsEmpty(const RingBuffer_t *rb)
{
    return (RingBuffer_Count(rb) == 0U);
}
