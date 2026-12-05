
#include <avr/interrupt.h>
#include <util/delay.h>
#include <stdint.h>

#include "usart.h"
#include "spi.h"
#include "mcp2515.h"
#include "timer.h"

#define TXREQ 0x08U

static void print_mcp_status(void)
{
    uart_print("CANSTAT: ");
    uart_print_hex8(mcp2515_read_reg(MCP_CANSTAT));

    uart_print(" CNF1: ");
    uart_print_hex8(mcp2515_read_reg(MCP_CNF1));

    uart_print(" CNF2: ");
    uart_print_hex8(mcp2515_read_reg(MCP_CNF2));

    uart_print(" CNF3: ");
    uart_print_hex8(mcp2515_read_reg(MCP_CNF3));

    uart_print(" TXB0CTRL: ");
    uart_print_hex8(mcp2515_read_reg(MCP_TXB0CTRL));

    uart_print(" EFLG: ");
    uart_print_hex8(mcp2515_read_reg(MCP_EFLG));

    uart_print(" CANINTF: ");
    uart_print_hex8(mcp2515_read_reg(MCP_CANINTF));

    uart_print(" TEC: ");
    uart_print_hex8(mcp2515_read_reg(0x1C));

    uart_println("");
}

int main(void)
{
    usart_init(9600);
    spi_init();
    timer0_init();
    sei();

    uart_println("\r\nMCP2515 DIAGNOSTIC START");

    mcp2515_reset();

    if (!mcp2515_set_mode(MCP_MODE_CONFIG))
    {
        uart_println("CONFIG MODE FAILED");
        while (1) {}
    }

    uart_println("CONFIG MODE SUCCESS");

    mcp2515_set_bitrate_500k_8mhz();

    mcp2515_write_reg(MCP_RXB0CTRL, 0x60);

    if (!mcp2515_set_mode(MCP_MODE_NORMAL))
    {
        uart_println("NORMAL MODE FAILED");
        while (1) {}
    }

    uart_println("NORMAL MODE SUCCESS");

    uint8_t tx[4] = {0x00, 0xBB, 0xCC, 0xDD};
    uint8_t count = 0U;
    uint32_t attempts = 0U;
    uint32_t successes = 0U;
    uint32_t failures = 0U;

    while (1)
    {
        tx[0] = count++;

        attempts++;

        if (mcp2515_send_std(0x321U, tx, 4U))
        {
            successes++;
        }
        else
        {
            failures++;
        }

        if ((attempts % 20U) == 0U)
        {
            uart_print("\r\nAttempts: ");
            uart_print_dec(attempts);

            uart_print(" Success: ");
            uart_print_dec(successes);

            uart_print(" Failures: ");
            uart_print_dec(failures);

            uart_println("");

            print_mcp_status();
        }

        _delay_ms(10);
    }
}
