#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdint.h>

#include "usart.h"
#include "spi.h"
#include "mcp2515.h"
#include "timer.h"

typedef enum
{
    NORMAL,
    UNAUTHORIZED_ID,
    EARLY_FRAME,
    LATE_FRAME,
    PAYLOAD_MISMATCH,
    MALFORMED_DLC,
    DUPLICATE_SEQUENCE,
    SKIPPED_SEQUENCE,
    OUT_OF_ORDER
} test_mode_t;

static uint8_t count = 0U;

static void run_test(test_mode_t mode, uint32_t duration)
{
    uint32_t start = millis();

    while ((uint32_t)(millis() - start) < duration)
    {
        uint16_t id = 0x321U;
        uint8_t len = 4U;

        uint8_t tx[4] = {
            count, 0xBB, 0xCC, 0xDD
        };

        switch (mode)
        {
            case UNAUTHORIZED_ID:
                id = 0x123U;
                break;

            case PAYLOAD_MISMATCH:
                tx[2] = 0x00U;
                break;

            case MALFORMED_DLC:
                len = 3U;
                break;

            case OUT_OF_ORDER:
                tx[0] = (uint8_t)(count - 5U);
                break;

            default:
                break;
        }

        if (mcp2515_send_std(id, tx, len))
        {
            switch (mode)
            {
                case DUPLICATE_SEQUENCE:
                case UNAUTHORIZED_ID:
                case OUT_OF_ORDER:
                    break;

                case SKIPPED_SEQUENCE:
                    count += 2U;
                    break;

                default:
                    count++;
                    break;
            }
        }

        if (mode == EARLY_FRAME)
            _delay_ms(4);
        else if (mode == LATE_FRAME)
            _delay_ms(30);
        else
            _delay_ms(10);
    }
}

int main(void)
{
    usart_init(9600);
    spi_init();
    timer0_init();
    sei();

    mcp2515_reset();

    if (!mcp2515_set_mode(MCP_MODE_CONFIG))
    {
        uart_println("CONFIG MODE FAILED");
        while (1) {}
    }

    mcp2515_set_bitrate_500k_8mhz();
    mcp2515_write_reg(MCP_RXB0CTRL, 0x60);

    if (!mcp2515_set_mode(MCP_MODE_NORMAL))
    {
        uart_println("NORMAL MODE FAILED");
        while (1) {}
    }

    uart_println("SECURITY DEMO STARTED");

    uart_println("1. BASELINE LEARNING");
    run_test(NORMAL, 10000U);

    uart_println("2. UNAUTHORIZED ID");
    run_test(UNAUTHORIZED_ID, 5000U);

    uart_println("3. EARLY FRAMES");
    run_test(EARLY_FRAME, 5000U);

    uart_println("4. LATE FRAMES");
    run_test(LATE_FRAME, 5000U);

    uart_println("5. PAYLOAD MISMATCH");
    run_test(PAYLOAD_MISMATCH, 5000U);

    uart_println("6. MALFORMED DLC");
    run_test(MALFORMED_DLC, 5000U);

    uart_println("7. DUPLICATE SEQUENCE");
    run_test(DUPLICATE_SEQUENCE, 5000U);

    uart_println("8. SKIPPED SEQUENCE");
    run_test(SKIPPED_SEQUENCE, 5000U);

    uart_println("9. OUT-OF-ORDER SEQUENCE");
    run_test(OUT_OF_ORDER, 5000U);

    uart_println("10. NORMAL TRAFFIC RESTORED");
    run_test(NORMAL, 10000U);

    uart_println("SECURITY DEMO COMPLETED");

    while (1)
    {
        run_test(NORMAL, 1000U);
    }
}