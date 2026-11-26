
#include <avr/interrupt.h>
#include <util/delay.h>
#include "usart.h"
#include "spi.h"
#include "mcp2515.h"
#include "timer.h"

int main(void)
{
    usart_init(9600);
    spi_init();
    timer0_init();
    sei();

    mcp2515_reset();
    mcp2515_set_bitrate_500k_8mhz();
    mcp2515_write_reg(MCP_RXB0CTRL, 0x60);
    mcp2515_set_mode(MCP_MODE_NORMAL);

    uint8_t tx[4] = {0x00, 0xBB, 0xCC, 0xDD};
    uint8_t count = 0;

    while (1)
    {
        tx[0] = count++;

        mcp2515_send_std(0x321, tx, 4);

        // No delay and no UART printing
    }
}
