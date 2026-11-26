
#include <stdint.h>
#include "stm32f446xx.h"
#include "can_types.h"
#include "can.h"

// Debug status variables
volatile status g_st_init;
volatile status g_st_filter;
volatile status g_st_irq;
volatile status g_st_start;

volatile uint32_t g_rx_count;

// UART2 debug helpers
static void uart2_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    (void)RCC->APB1ENR;

    GPIOA->MODER =
        (GPIOA->MODER & ~(3U << 4)) | (2U << 4);

    GPIOA->AFR[0] =
        (GPIOA->AFR[0] & ~(0xFU << 8)) | (7U << 8);

    USART2->BRR = 139;
    USART2->CR1 = USART_CR1_UE | USART_CR1_TE;
}

static void uart2_putc(char c)
{
    while (!(USART2->SR & USART_SR_TXE)) {}
    USART2->DR = (uint8_t)c;
}

static void uart2_puts(const char *s)
{
    while (*s)
        uart2_putc(*s++);
}

static void uart2_hex(uint32_t v, uint8_t digits)
{
    static const char h[] = "0123456789ABCDEF";

    for (int8_t i = (int8_t)digits - 1; i >= 0; i--)
        uart2_putc(h[(v >> (4U * i)) & 0xFU]);
}

/*
 * Simple blocking delay.
 *
 * Assumes system clock is approximately 16 MHz.
 * This is only for the controlled test, not production timing.
 */
static void delay_ms(uint32_t ms)
{
    while (ms--)
    {
        for (volatile uint32_t i = 0; i < 4000U; i++)
        {
            __NOP();
        }
    }
}

int main(void)
{
    can_config_t abc = {
        1, 1, 16000000, 500000, 625,
        0, true, true, false, false, false, false, false
    };

    frame_t rx;
    can_rx_stats_t stats;

    uint32_t popped = 0U;

    uart2_init();

    // 1. Initialize CAN
    g_st_init = can_init(&abc);

    if (g_st_init != OK)
        while (1) {}

    // 2. Configure FIFO0 acceptance filter
    g_st_filter = can_filter_accept_all(0U);

    if (g_st_filter != OK)
        while (1) {}

    // 3. Enable FIFO0 RX interrupt
    g_st_irq = can_rx_interrupt_enable(5U);

    if (g_st_irq != OK)
        while (1) {}

    // 4. Start CAN
    g_st_start = can_start();

    if (g_st_start != OK)
        while (1) {}

    // frame_t rx;
    // can_rx_stats_t stats;

    uint32_t popped_count = 0U;
    uint32_t last_stats_count = 0U;

while (1)
{
    while (can_rx_pop(&rx))
    {
        popped_count++;
    }

    if ((popped_count - last_stats_count) >= 1000U)
    {
        last_stats_count = popped_count;

        can_get_rx_stats(&stats);

        uart2_puts("\r\n--- CAN STRESS TEST ---\r\n");

        uart2_puts("Popped: ");
        uart2_hex(popped_count, 8U);

        uart2_puts("\r\nReceived: ");
        uart2_hex(stats.rx_frames, 8U);

        uart2_puts("\r\nQueued: ");
        uart2_hex(stats.queued_frames, 8U);

        uart2_puts("\r\nDropped: ");
        uart2_hex(stats.dropped_frames, 8U);

        uart2_puts("\r\nFIFO Overruns: ");
        uart2_hex(stats.fifo_overruns, 8U);

        uart2_puts("\r\n-----------------------\r\n");
    }
}
}
