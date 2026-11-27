
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "stm32f446xx.h"
#include "can_types.h"
#include "can.h"

/* ============================================================
 * GLOBAL VARIABLES
 * ============================================================ */

static volatile uint32_t g_millis = 0U;

volatile status g_st_init;
volatile status g_st_filter;
volatile status g_st_irq;
volatile status g_st_start;

volatile uint32_t g_rx_count;


/* ============================================================
 * UART2 DEBUG FUNCTIONS
 * PA2 = USART2_TX
 * Baud rate = 115200 at 16 MHz
 * ============================================================ */

static void uart2_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    (void)RCC->APB1ENR;

    GPIOA->MODER =
        (GPIOA->MODER & ~(3U << 4)) | (2U << 4);

    GPIOA->AFR[0] =
        (GPIOA->AFR[0] & ~(0xFU << 8)) | (7U << 8);

    USART2->BRR = 139U;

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
    {
        uart2_putc(*s++);
    }
}


static void uart2_hex(uint32_t value, uint8_t digits)
{
    static const char hex[] = "0123456789ABCDEF";

    for (int8_t i = (int8_t)digits - 1; i >= 0; i--)
    {
        uart2_putc(hex[(value >> (4U * i)) & 0xFU]);
    }
}


/* ============================================================
 * SYSTICK: 1 ms TIMEBASE
 * Assumes HCLK = 16 MHz
 * ============================================================ */

#define SYSTEM_CLOCK_HZ 16000000U

static void systick_init(void)
{
    SysTick->CTRL = 0U;

    SysTick->LOAD = (SYSTEM_CLOCK_HZ / 1000U) - 1U;

    SysTick->VAL = 0U;

    SysTick->CTRL =
        SysTick_CTRL_CLKSOURCE_Msk |
        SysTick_CTRL_TICKINT_Msk   |
        SysTick_CTRL_ENABLE_Msk;
}


void SysTick_Handler(void)
{
    g_millis++;
}


static uint32_t millis(void)
{
    return g_millis;
}


/* ============================================================
 * CAN CONFIGURATION
 * ============================================================ */

static can_config_t can_cfg =
{
    CAN_INSTANCE_1,
    CAN_PINS_PA11_PA12,
    16000000U,
    500000U,
    625U,
    CAN_MODE_NORMAL,
    true,       // Automatic retransmission
    false,      // Manual bus-off recovery
    false,      // TX priority by request order
    false,      // RX FIFO locked mode
    false,      // Time-triggered communication
    false,      // Automatic wakeup
    false       // Debug freeze
};


/* ============================================================
 * CAN FILTER CONFIGURATION
 *
 * Bank 0
 * FIFO 0
 * 32-bit mask mode
 * Standard identifier 0x321
 * ============================================================ */

static can_filter_config_t filter_cfg =
{
    .bank     = 0U,
    .fifo     = 0U,
    .mode     = CAN_FILTER_MASK,
    .extended = false,
    .id1      = 0x321U,
    .id2      = 0x7FFU
};


/* ============================================================
 * CAN ERROR MONITOR
 * ============================================================ */

static void can_error_monitor(void)
{
    can_error_status_t error_status;

    if (can_get_error_status(&error_status) != OK)
    {
        return;
    }

    uart2_puts("TEC: ");
    uart2_hex(error_status.transmit_error_count, 2U);

    uart2_puts(" REC: ");
    uart2_hex(error_status.receive_error_count, 2U);

    uart2_puts(" LEC: ");
    uart2_hex(error_status.last_error_code, 1U);

    uart2_puts(" BOFF: ");
    uart2_hex(error_status.bus_off, 1U);

    uart2_puts("\r\n");
}


/* ============================================================
 * BUS-OFF MONITOR
 * ============================================================ */

static bool recovery_requested = false;
static bool bus_off_detected = false;


static void can_bus_off_monitor(void)
{
    can_error_status_t error_status;
    status st;

    st = can_get_error_status(&error_status);

    if (st != OK)
    {
        return;
    }

    if (error_status.bus_off)
    {
        if (!bus_off_detected)
        {
            uart2_puts("\r\nCAN BUS OFF DETECTED\r\n");

            bus_off_detected = true;
        }

        if (!recovery_requested)
        {
            st = can_recover_from_bus_off();

            if (st == OK)
            {
                recovery_requested = true;

                uart2_puts("MANUAL RECOVERY INITIATED\r\n");
            }
            else
            {
                uart2_puts("RECOVERY REQUEST FAILED\r\n");
            }
        }
    }
    else if (bus_off_detected)
    {
        uart2_puts("CAN BUS RECOVERED\r\n");

        bus_off_detected = false;
        recovery_requested = false;
    }
}


/* ============================================================
 * PRINT RECEIVED CAN FRAME
 * ============================================================ */

static void print_can_frame(const frame_t *frame)
{
    if (frame == NULL)
    {
        return;
    }

    uart2_puts("\r\nRX ID: ");

    uart2_hex(frame->ID, frame->extended ? 8U : 3U);

    uart2_puts(" DLC: ");

    uart2_hex(frame->len, 1U);

    uart2_puts(" DATA: ");

    for (uint8_t i = 0U; i < frame->len; i++)
    {
        uart2_hex(frame->data[i], 2U);
        uart2_putc(' ');
    }

    uart2_puts("\r\n");
}


/* ============================================================
 * MAIN
 * ============================================================ */

int main(void)
{
    frame_t rx;

    uint32_t last_monitor_time = 0U;

    systick_init();

    uart2_init();

    uart2_puts("\r\nCAN FILTER TEST STARTING\r\n");


    /* 1. Initialize CAN */

    g_st_init = can_init(&can_cfg);

    if (g_st_init != OK)
    {
        uart2_puts("CAN INIT FAILED\r\n");

        while (1) {}
    }

    uart2_puts("CAN INIT SUCCESS\r\n");


    /* 2. Configure acceptance filter */

/* 2. Configure acceptance filter */

    g_st_filter = can_filter_accept_all(0U);

    if (g_st_filter != OK)
    {
        uart2_puts("CAN FILTER CONFIGURATION FAILED\r\n");

        while (1) {}
    }

    uart2_puts("CAN FILTER CONFIGURED\r\n");
    uart2_puts("ACCEPTING ALL CAN FRAMES ON FIFO0\r\n");


    /* 3. Enable FIFO0 RX interrupt */

    g_st_irq = can_rx_interrupt_enable(5U);

    if (g_st_irq != OK)
    {
        uart2_puts("CAN RX INTERRUPT FAILED\r\n");

        while (1) {}
    }

    uart2_puts("CAN RX INTERRUPT ENABLED\r\n");


    /* 4. Start CAN */

    g_st_start = can_start();

    if (g_st_start != OK)
    {
        uart2_puts("CAN START FAILED\r\n");

        while (1) {}
    }

    uart2_puts("CAN START SUCCESS\r\n");

    uart2_puts("\r\nWaiting for CAN frames...\r\n");


    /* 5. Main application loop */

    while (1)
    {
        uint32_t now = millis();

        /* Read frames from software ring buffer */

        while (can_rx_pop(&rx))
        {
            g_rx_count++;

            print_can_frame(&rx);
        }


        /* Print CAN error status every 250 ms */

        if ((now - last_monitor_time) >= 250U)
        {
            last_monitor_time = now;

            can_error_monitor();
        }


        /* Monitor bus-off condition */

        can_bus_off_monitor();
    }
}
