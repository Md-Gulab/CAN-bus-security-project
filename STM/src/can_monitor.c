#include "can.h"
#include "timestamp.h"
#include "can_monitor.h"

#define MONITOR_RX_IRQ_PRIORITY 5U

volatile uint8_t g_monitor_step = 0U;

static can_config_t monitor_cfg =
{
    CAN_INSTANCE_1,
    CAN_PINS_PB8_PB9,
    16000000U,
    500000U,
    625U,
    CAN_MODE_NORMAL,     /* overwritten in can_monitor_start */
    false,              /* Disable automatic retransmission (NART) */
    false,              /* Manual bus-off recovery */
    false,              /* TXFP */
    false,              /* RX FIFO locked */
    true,               /* Enable TTCM hardware timestamp */
    false,              /* Auto wake-up */
    false               /* Debug freeze */
};


status can_monitor_start(bool silent)
{
    status st;

    monitor_cfg.mode = silent ? CAN_MODE_SILENT : CAN_MODE_NORMAL;

    /* Step 1: Start timestamp timer */
    g_monitor_step = 1U;
    timestamp_init();

    /* Step 2: Initialize CAN peripheral */
    g_monitor_step = 2U;
    st = can_init(&monitor_cfg);
    if (st != OK)
        return st;

    /* Step 3: Accept all standard and extended CAN IDs */
    g_monitor_step = 3U;

    st = can_filter_accept_all(0U);
    if (st != OK)
        return st;

    /* Step 4: Enable RX interrupt */
    g_monitor_step = 4U;
    st = can_rx_interrupt_enable(MONITOR_RX_IRQ_PRIORITY);
    if (st != OK)
        return st;

    /* Step 5: Start CAN controller */
    g_monitor_step = 5U;
    return can_start();
}
