#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "stm32f446xx.h"
#include "can_types.h"
#include "can.h"

/* ============================================================
 * GLOBALS (kept global so GDB can always print them)
 * ============================================================ */

volatile status   g_st_init;
volatile status   g_st_filter;
volatile status   g_st_irq;
volatile status   g_st_start;
volatile uint32_t g_rx_count = 0U;

static volatile uint32_t g_millis = 0U;


/* ============================================================
 * UART2 DEBUG OUTPUT (ST-LINK virtual COM port)
 * PA2 = USART2_TX, 115200 baud at 16 MHz
 * ============================================================ */

static void uart2_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    (void)RCC->APB1ENR;

    GPIOA->MODER  = (GPIOA->MODER  & ~(3U << 4))   | (2U << 4);   /* PA2 alternate function */
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~(0xFU << 8)) | (7U << 8);   /* AF7 = USART2           */

    USART2->BRR = 139U;                                           /* 16 MHz / 115200        */
    USART2->CR1 = USART_CR1_UE | USART_CR1_TE;
}

static void uart2_putc(char c)
{
    while (!(USART2->SR & USART_SR_TXE)) {}
    USART2->DR = (uint8_t)c;
}

static void uart2_puts(const char *s)
{
    while (*s) { uart2_putc(*s++); }
}

static void uart2_hex(uint32_t value, uint8_t digits)
{
    static const char hex[] = "0123456789ABCDEF";

    for (int8_t i = (int8_t)digits - 1; i >= 0; i--)
    {
        uart2_putc(hex[(value >> (uint32_t)(4 * i)) & 0xFU]);
    }
}

static void uart2_dec(uint32_t value)
{
    char    buf[10];
    uint8_t n = 0U;

    do {
        buf[n++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);

    while (n > 0U) { uart2_putc(buf[--n]); }
}

static void halt_with(const char *msg)
{
    uart2_puts(msg);
    uart2_puts("\r\n");
    while (1) {}
}


/* ============================================================
 * SYSTICK: 1 ms time base (assumes HCLK = 16 MHz)
 * ============================================================ */

#define SYSTEM_CLOCK_HZ 16000000U

static void systick_init(void)
{
    SysTick->CTRL = 0U;
    SysTick->LOAD = (SYSTEM_CLOCK_HZ / 1000U) - 1U;
    SysTick->VAL  = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk |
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
 * Wiring must match: transceiver RX -> PB8, transceiver TX -> PB9
 * ============================================================ */

static can_config_t can_cfg =
{
    CAN_INSTANCE_1,
    CAN_PINS_PB8_PB9,
    16000000U,          /* PCLK1 (HSI, no PLL)           */
    500000U,            /* bitrate                       */
    625U,               /* sample point: 62.5 %          */
    CAN_MODE_NORMAL,
    true,               /* automatic retransmission      */
    false,              /* automatic bus-off recovery    */
    false,              /* TX priority by request order  */
    false,              /* RX FIFO locked mode           */
    false,              /* time-triggered mode           */
    false,              /* automatic wake-up             */
    false               /* debug freeze                  */
};


/* ============================================================
 * ERROR + BUS-OFF MONITOR
 * Checked every 250 ms, but a line is printed only when
 * something changed, so the frame log stays readable.
 * ============================================================ */

static void can_status_monitor(void)
{
    static can_error_status_t last;
    static bool last_valid         = false;
    static bool bus_off_seen       = false;
    static bool recovery_requested = false;

    can_error_status_t cur;

    if (can_get_error_status(&cur) != OK)
    {
        return;
    }

    bool changed = !last_valid ||
                   (cur.transmit_error_count != last.transmit_error_count) ||
                   (cur.receive_error_count  != last.receive_error_count)  ||
                   (cur.last_error_code      != last.last_error_code)      ||
                   (cur.bus_off              != last.bus_off);

    if (changed)
    {
        uart2_puts("ERR  TEC=");  uart2_hex(cur.transmit_error_count, 2U);
        uart2_puts(" REC=");      uart2_hex(cur.receive_error_count, 2U);
        uart2_puts(" LEC=");      uart2_hex(cur.last_error_code, 1U);
        uart2_puts(" BOFF=");     uart2_hex(cur.bus_off, 1U);
        uart2_puts("\r\n");

        last       = cur;
        last_valid = true;
    }

    if (cur.bus_off)
    {
        if (!bus_off_seen)
        {
            uart2_puts("CAN BUS OFF DETECTED\r\n");
            bus_off_seen = true;
        }

        if (!recovery_requested)
        {
            if (can_recover_from_bus_off() == OK)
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
    else if (bus_off_seen)
    {
        uart2_puts("CAN BUS RECOVERED\r\n");
        bus_off_seen       = false;
        recovery_requested = false;
    }
}


/* ============================================================
 * PRINT ONE RECEIVED FRAME
 * ============================================================ */

static void print_can_frame(const frame_t *frame, uint32_t number)
{
    if (frame == NULL)
    {
        return;
    }

    uart2_puts("#");
    uart2_dec(number);
    uart2_puts(" RX ID=0x");
    uart2_hex(frame->ID, frame->extended ? 8U : 3U);
    uart2_puts(" DLC=");
    uart2_hex(frame->len, 1U);
    uart2_puts(" DATA:");

    for (uint8_t i = 0U; i < frame->len; i++)
    {
        uart2_putc(' ');
        uart2_hex(frame->data[i], 2U);
    }

    uart2_puts("\r\n");
}


/* ============================================================
 * MAIN
 * ============================================================ */

int main(void)
{
    frame_t  rx;
    uint32_t last_check = 0U;

    systick_init();
    uart2_init();

    uart2_puts("\r\nSTM32 CAN RECEIVER STARTING\r\n");

    /* 1. Initialise CAN (stays in init mode) */
    g_st_init = can_init(&can_cfg);
    if (g_st_init != OK) { halt_with("CAN INIT FAILED"); }
    uart2_puts("CAN INIT OK\r\n");

    /* 2. Accept every frame on FIFO0 */
    g_st_filter = can_filter_accept_all(0U);
    if (g_st_filter != OK) { halt_with("CAN FILTER FAILED"); }
    uart2_puts("CAN FILTER OK (accept all, FIFO0)\r\n");

    /* 3. Enable the FIFO0 receive interrupt */
    g_st_irq = can_rx_interrupt_enable(5U);
    if (g_st_irq != OK) { halt_with("CAN RX INTERRUPT FAILED"); }
    uart2_puts("CAN RX INTERRUPT OK\r\n");

    /* 4. Leave init mode and join the bus */
    g_st_start = can_start();
    if (g_st_start != OK) { halt_with("CAN START FAILED (check wiring, power, termination)"); }
    uart2_puts("CAN START OK\r\n");

    uart2_puts("Waiting for CAN frames...\r\n");

    /* 5. Main loop */
    while (1)
    {
        /* drain the software ring buffer filled by the RX interrupt */
        while (can_rx_pop(&rx))
        {
            g_rx_count++;
            print_can_frame(&rx, g_rx_count);
        }

        /* error and bus-off status, every 250 ms */
        uint32_t t = millis();
        if ((t - last_check) >= 250U)
        {
            last_check = t;
            can_status_monitor();
        }
    }
}