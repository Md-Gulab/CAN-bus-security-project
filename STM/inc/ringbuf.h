#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Ring buffer configuration.
 * Override FRAME_SIZE in your project build settings or before including
 * this header, e.g. #define FRAME_SIZE 128
 */
#ifndef FRAME_SIZE
#define FRAME_SIZE          64U
#endif

#define RING_BUFFER_CAPACITY 32U

#if (RING_BUFFER_CAPACITY & (RING_BUFFER_CAPACITY - 1U)) != 0
#error "RING_BUFFER_CAPACITY must be a power of two"
#endif

typedef struct
{
    uint8_t  data[RING_BUFFER_CAPACITY][FRAME_SIZE];

    /*
     * Monotonically increasing counters.
     * head is written only by the producer.
     * tail is written only by the consumer.
     */
    volatile uint32_t head;
    volatile uint32_t tail;
} RingBuffer_t;

// Initialize or reset the ring buffer
void RingBuffer_Init(RingBuffer_t *rb);

/*
 * Insert exactly one FRAME_SIZE-byte frame.
 * Returns false if the buffer is full.
 */
bool RingBuffer_Push(RingBuffer_t *rb, const uint8_t *frame);

/*
 * Remove the oldest frame into 'frame'.
 * Returns false if the buffer is empty.
 */
bool RingBuffer_Pop(RingBuffer_t *rb, uint8_t *frame);

// Number of frames currently queued (0 to 32)
uint32_t RingBuffer_Count(const RingBuffer_t *rb);

// True when all 32 slots are occupied
bool RingBuffer_IsFull(const RingBuffer_t *rb);

// True when no frames are queued
bool RingBuffer_IsEmpty(const RingBuffer_t *rb);

#endif 
