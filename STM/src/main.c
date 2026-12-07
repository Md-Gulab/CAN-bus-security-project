#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "stm32f446xx.h"
#include "can_types.h"
#include "can.h"
#include "can_monitor.h"
#include "can_stats.h"
#include "security_log.h"
#include "timestamp.h"

/* 0 = normal mode (acknowledges frames, never transmits)
 * 1 = silent mode (needs a THIRD node on the bus to acknowledge) */
#define MONITOR_SILENT 0

/* ============================================================
 * GLOBALS (kept global so GDB can always print them)
 * ============================================================ */

volatile status   g_st_monitor;
volatile uint32_t g_rx_count = 0U;

static volatile uint32_t g_millis = 0U;

/* ============================================================
 * EXPECTED CAN IDs
 * ============================================================ */

typedef struct
{
    uint32_t id;
    bool extended;
} expected_can_id_t;

#define EXPECTED_CAN_ID_COUNT  1U

static const expected_can_id_t expected_can_ids[EXPECTED_CAN_ID_COUNT] =
{
    { 0x321U, false }  /* Standard 11-bit CAN ID */
};

static bool is_expected_can_id(const frame_t *frame)
{
    if (frame == NULL)
    {
        return false;
    }

    for (uint8_t i = 0U; i < EXPECTED_CAN_ID_COUNT; i++)
    {
        if ((frame->ID == expected_can_ids[i].id) &&
            (frame->extended == expected_can_ids[i].extended))
        {
            return true;
        }
    }

    return false;
}

static uint32_t unexpected_frame_count = 0U;
static uint32_t unexpected_last_id = 0U;
static bool unexpected_last_extended = false;

/* ============================================================
 * PAYLOAD ANOMALY DETECTION
 * Expected ID: 0x321 (Standard)
 * Expected payload: [Variable, 0xBB, 0xCC, 0xDD]
 * ============================================================ */

#define EXPECTED_PAYLOAD_LENGTH  4U

static const uint8_t expected_payload[EXPECTED_PAYLOAD_LENGTH] =
{
    0x00U,   /* Byte 0: Variable counter, not validated */
    0xBBU,
    0xCCU,
    0xDDU
};

static uint32_t payload_anomaly_count = 0U;
static uint32_t malformed_dlc_count = 0U;

static uint8_t payload_last_bad_index = 0xFFU;
static uint8_t payload_last_expected = 0U;
static uint8_t payload_last_actual = 0U;

static bool previous_error_warning = false;
static bool previous_error_passive = false;
static bool previous_bus_off = false;

static uint32_t error_warning_count = 0U;
static uint32_t error_passive_count = 0U;
static uint32_t bus_off_count = 0U;
static uint32_t bus_off_recovery_count = 0U;

/* ============================================================
 * CAN SEQUENCE ANOMALY DETECTION
 * Monitors DATA[0] of standard CAN ID 0x321
 * ============================================================ */

static bool sequence_initialized = false;

static uint8_t last_sequence = 0U;

static uint32_t duplicate_sequence_count = 0U;
static uint32_t skipped_sequence_count = 0U;
static uint32_t out_of_order_count = 0U;

static uint8_t last_received_sequence = 0U;
static uint8_t expected_sequence = 0U;

static void record_security_event(
    security_event_type_t type,
    uint32_t timestamp_us,
    const frame_t *frame,
    uint32_t detail1,
    uint32_t detail2,
    uint32_t detail3
);

static void monitor_can_error_state(void)
{
    can_error_status_t status;

    if (can_get_error_status(&status) != OK)
    {
        return;
    }

    uint32_t now = timestamp_us();

    if (status.error_warning && !previous_error_warning)
    {
        error_warning_count++;

        record_security_event(
            SEC_EVENT_ERROR_WARNING,
            now,
            NULL,
            status.transmit_error_count,
            status.receive_error_count,
            status.last_error_code
        );
    }

    if (status.error_passive && !previous_error_passive)
    {
        error_passive_count++;

        record_security_event(
            SEC_EVENT_ERROR_PASSIVE,
            now,
            NULL,
            status.transmit_error_count,
            status.receive_error_count,
            status.last_error_code
        );
    }

    if (status.bus_off && !previous_bus_off)
    {
        bus_off_count++;

        record_security_event(
            SEC_EVENT_BUS_OFF,
            now,
            NULL,
            status.transmit_error_count,
            status.receive_error_count,
            status.last_error_code
        );
    }

    if (!status.bus_off && previous_bus_off)
    {
        bus_off_recovery_count++;

        record_security_event(
            SEC_EVENT_BUS_OFF_RECOVERY,
            now,
            NULL,
            status.transmit_error_count,
            status.receive_error_count,
            status.last_error_code
        );
    }

    previous_error_warning = status.error_warning;
    previous_error_passive = status.error_passive;
    previous_bus_off = status.bus_off;
}

static void record_security_event(
    security_event_type_t type,
    uint32_t timestamp_us,
    const frame_t *frame,
    uint32_t detail1,
    uint32_t detail2,
    uint32_t detail3)
{
    security_event_t event = {0};

    event.type = type;
    event.timestamp_us = timestamp_us;

    if (frame != NULL)
    {
        event.has_can_id = true;
        event.can_id = frame->ID;
        event.extended = frame->extended;
    }

    event.detail1 = detail1;
    event.detail2 = detail2;
    event.detail3 = detail3;

    (void)security_log_push(&event);
}


static bool validate_payload(const frame_t *frame)
{
    if (frame == NULL)
        return false;

    if (frame->len != EXPECTED_PAYLOAD_LENGTH)
    {
        if (malformed_dlc_count < UINT32_MAX)
            malformed_dlc_count++;

        if (payload_anomaly_count < UINT32_MAX)
            payload_anomaly_count++;

        payload_last_bad_index = 0xFFU;
        payload_last_expected = EXPECTED_PAYLOAD_LENGTH;
        payload_last_actual = frame->len;

        record_security_event(
            SEC_EVENT_MALFORMED_DLC,
            frame->time_stamps,
            frame,
            EXPECTED_PAYLOAD_LENGTH,
            frame->len,
            0U
        );

        return false;
    }

    for (uint8_t i = 1U; i < EXPECTED_PAYLOAD_LENGTH; i++)
    {
        if (frame->data[i] != expected_payload[i])
        {
            if (payload_anomaly_count < UINT32_MAX)
                payload_anomaly_count++;

            payload_last_bad_index = i;
            payload_last_expected = expected_payload[i];
            payload_last_actual = frame->data[i];

            record_security_event(
                SEC_EVENT_PAYLOAD_MISMATCH,
                frame->time_stamps,
                frame,
                i,
                expected_payload[i],
                frame->data[i]
            );

            return false;
        }
    }

    return true;
}


static void validate_sequence(const frame_t *frame)
{
    if ((frame == NULL) ||
        (frame->len != EXPECTED_PAYLOAD_LENGTH) ||
        (frame->remote))
    {
        return;
    }

    uint8_t received = frame->data[0];

    last_received_sequence = received;

    if (!sequence_initialized)
    {
        last_sequence = received;
        expected_sequence = (uint8_t)(last_sequence + 1U);
        sequence_initialized = true;
        return;
    }

    if (received == last_sequence)
    {
        if (duplicate_sequence_count < UINT32_MAX)
            duplicate_sequence_count++;

        record_security_event(
            SEC_EVENT_DUPLICATE_SEQUENCE,
            frame->time_stamps,
            frame,
            expected_sequence,
            received,
            0U
        );

        return;
    }

    uint8_t distance = (uint8_t)(received - last_sequence);

    if (distance <= 127U)
    {
        if (distance > 1U)
        {
            uint32_t missing = (uint32_t)distance - 1U;

            if (UINT32_MAX - skipped_sequence_count < missing)
                skipped_sequence_count = UINT32_MAX;
            else
                skipped_sequence_count += missing;

            record_security_event(
                SEC_EVENT_SKIPPED_SEQUENCE,
                frame->time_stamps,
                frame,
                expected_sequence,
                received,
                missing
            );
        }

        last_sequence = received;
    }
    else
    {
        if (out_of_order_count < UINT32_MAX)
            out_of_order_count++;

        record_security_event(
            SEC_EVENT_OUT_OF_ORDER,
            frame->time_stamps,
            frame,
            expected_sequence,
            received,
            0U
        );

        return;
    }

    expected_sequence = (uint8_t)(last_sequence + 1U);
}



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

static void print_security_event(const security_event_t *event)
{
    if (event == NULL)
    {
        return;
    }

    uart2_puts("[");
    uart2_dec(event->timestamp_us);
    uart2_puts(" us] ");

    uart2_puts(security_log_event_name(event->type));

    if (event->has_can_id)
    {
        uart2_puts(" ID=0x");

        uart2_hex(event->can_id,
                  event->extended ? 8U : 3U);

        uart2_puts(event->extended ? " EXT" : " STD");
    }

    uart2_puts(" D1=");
    uart2_dec(event->detail1);

    uart2_puts(" D2=");
    uart2_dec(event->detail2);

    uart2_puts(" D3=");
    uart2_dec(event->detail3);

    uart2_puts("\r\n");
}

static void process_security_log(void)
{
    security_event_t event;

    if (security_log_pop(&event))
    {
        print_security_event(&event);
    }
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
 * ERROR + BUS-OFF MONITOR
 * Checked every 250 ms; a line is printed only on change.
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
 * PRINT ONE RECEIVED FRAME WITH ITS TIMESTAMP
 * t  = microseconds since the timer started
 * dt = microseconds since the previous frame
 * ============================================================ */

// static uint32_t last_frame_us = 0U;
static uint32_t last_frame_us = 0U;

static uint16_t last_can_timestamp = 0U;
static bool can_timestamp_valid = false;

static void print_can_frame(const frame_t *frame, uint32_t number)
{
    if (frame == NULL)
        return;

    /* Software timestamp interval */
    uint32_t sw_dt = frame->time_stamps - last_frame_us;
    last_frame_us = frame->time_stamps;

    /* Hardware timestamp interval (16-bit wrap-safe) */
    uint16_t hw_dt_ticks = 0U;
    bool hw_dt_valid = can_timestamp_valid;

    if (hw_dt_valid)
    {
        hw_dt_ticks =
            (uint16_t)(frame->can_timestamp - last_can_timestamp);
    }

    last_can_timestamp = frame->can_timestamp;
    can_timestamp_valid = true;

    uart2_puts("#");
    uart2_dec(number);

    uart2_puts(" sw_t=");
    uart2_dec(frame->time_stamps);

    uart2_puts("us sw_dt=");
    uart2_dec(sw_dt);
    uart2_puts("us");

    uart2_puts(" hw_t=0x");
    uart2_hex(frame->can_timestamp, 4U);

    uart2_puts(" hw_dt=");

    if (hw_dt_valid)
    {
        /* 500 kbit/s = 2 us per CAN bit-time tick */
        uart2_dec((uint32_t)hw_dt_ticks * 2U);
        uart2_puts("us");
    }
    else
    {
        uart2_puts("FIRST");
    }

    uart2_puts(" ID=0x");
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

static void uart2_dec64(uint64_t value)
{
    char buf[20];
    uint8_t n = 0U;

    do
    {
        buf[n++] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    while (value != 0U);

    while (n > 0U)
    {
        uart2_putc(buf[--n]);
    }
}

static void print_can_statistics(void)
{
    uart2_puts("\r\n========== CAN STATISTICS ==========\r\n");

    for (uint8_t i = 0U; i < can_stats_get_count(); i++)
    {
        const can_id_stats_t *s = can_stats_get(i);

        if (s == NULL)
        {
            continue;
        }

        uart2_puts("ID: 0x");
        uart2_hex(s->id, s->extended ? 8U : 3U);

        uart2_puts(s->extended ? " EXT" : " STD");

        uart2_puts(" Frames: ");
        uart2_dec64(s->frame_count);

        uart2_puts(" DLC: ");
        uart2_dec(s->last_dlc);

        if (s->interval_count > 0U)
        {
            uint64_t avg =
                s->interval_sum_us / s->interval_count;

            uart2_puts("\r\n  Min interval: ");
            uart2_dec(s->min_interval_us);
            uart2_puts(" us");

            uart2_puts("\r\n  Max interval: ");
            uart2_dec(s->max_interval_us);
            uart2_puts(" us");

            uart2_puts("\r\n  Avg interval: ");
            uart2_dec64(avg);
            uart2_puts(" us");
            uart2_puts("\r\n  Baseline samples: ");
            uart2_dec(s->baseline_sample_count);

            uart2_puts("\r\n  Baseline period: ");

            if (s->baseline_ready)
            {
                uart2_dec(s->baseline_period_us);
                uart2_puts(" us");

                uart2_puts("\r\n  Baseline status: READY");
            }
            else
            {
                uart2_puts("LEARNING");

                uart2_puts("\r\n  Baseline status: LEARNING");
            }
        }
        else
        {
            uart2_puts("\r\n  Waiting for another frame");

            uart2_puts("Update calls: ");
        uart2_dec64(g_stats_update_calls);

        uart2_puts("\r\nSuccessful updates: ");
        uart2_dec64(g_stats_successful_updates);

        uart2_puts("\r\nAllocation failures: ");
        uart2_dec64(g_stats_allocation_failures);

        uart2_puts("\r\nTracked IDs: ");
        uart2_dec64(can_stats_get_count());

        
        }
        uart2_puts("\r\n  Early anomalies: ");
        uart2_dec(s->early_anomaly_count);

        uart2_puts("\r\n  Late anomalies: ");
        uart2_dec(s->late_anomaly_count);

        uart2_puts("\r\n  Total anomalies: ");
        uart2_dec((uint32_t)(
            s->early_anomaly_count + s->late_anomaly_count
        ));

        



        uart2_puts("\r\n======================================\r\n");


    }

    uart2_puts("Tracked IDs: ");
    uart2_dec(can_stats_get_count());

    uart2_puts("\r\nTable full events: ");
    uart2_dec(can_stats_get_table_full_count());

        uart2_puts("\r\n========== SECURITY MONITOR ==========");
        uart2_puts("\r\nUnexpected frames: ");
        uart2_dec(unexpected_frame_count);

        if (unexpected_frame_count > 0U)
        {
            uart2_puts("\r\nLast unexpected ID: 0x");
            uart2_hex(unexpected_last_id,
                    unexpected_last_extended ? 8U : 3U);

            uart2_puts(unexpected_last_extended
                    ? " (Extended)"
                    : " (Standard)");
        }

    uart2_puts("\r\n====================================\r\n");

        uart2_puts("\r\n========== PAYLOAD MONITOR ==========");

    uart2_puts("\r\nPayload anomalies: ");
    uart2_dec(payload_anomaly_count);

    uart2_puts("\r\nMalformed DLC frames: ");
    uart2_dec(malformed_dlc_count);

    if (payload_anomaly_count > 0U)
    {
        uart2_puts("\r\nLast invalid byte index: ");

        if (payload_last_bad_index == 0xFFU)
        {
            uart2_puts("DLC");
        }
        else
        {
            uart2_dec(payload_last_bad_index);
        }

        uart2_puts("\r\nExpected value: 0x");
        uart2_hex(payload_last_expected, 2U);

        uart2_puts("\r\nReceived value: 0x");
        uart2_hex(payload_last_actual, 2U);
    }

    uart2_puts("\r\n======================================\r\n");

    uart2_puts("\r\n========== SEQUENCE MONITOR ==========");

    uart2_puts("\r\nDuplicate sequences: ");
    uart2_dec(duplicate_sequence_count);

    uart2_puts("\r\nSkipped sequence values: ");
    uart2_dec(skipped_sequence_count);

    uart2_puts("\r\nOut-of-order sequences: ");
    uart2_dec(out_of_order_count);

    if (sequence_initialized)
    {
        uart2_puts("\r\nLast received sequence: 0x");
        uart2_hex(last_received_sequence, 2U);

        uart2_puts("\r\nExpected next sequence: 0x");
        uart2_hex(expected_sequence, 2U);
    }

    uart2_puts("\r\n========== CAN ERROR MONITOR ==========");

    uart2_puts("\r\nError warning events: ");
    uart2_dec(error_warning_count);

    uart2_puts("\r\nError passive events: ");
    uart2_dec(error_passive_count);

    uart2_puts("\r\nBus-off events: ");
    uart2_dec(bus_off_count);

    uart2_puts("\r\nBus-off recovery events: ");
    uart2_dec(bus_off_recovery_count);

    can_error_status_t err_status;
        can_get_error_status(&err_status);

        uart2_puts("\r\nTEC: ");
        uart2_dec(err_status.transmit_error_count);

        uart2_puts("\r\nREC: ");
        uart2_dec(err_status.receive_error_count);

        uart2_puts("\r\nLEC: ");
        uart2_dec(err_status.last_error_code);

    uart2_puts("\r\n========== SECURITY LOGGER ==========");

    uart2_puts("\r\nPending events: ");
    uart2_dec(security_log_pending());

    uart2_puts("\r\nDropped events: ");
    uart2_dec(security_log_dropped());

       

   

    uart2_puts("\r\n======================================\r\n");
}


/* ============================================================
 * MAIN
 * ============================================================ */

int main(void)
{
    frame_t  rx;
    uint32_t last_check = 0U;

    uint32_t last_stats_print = 0U;

    systick_init();
    uart2_init();

    uart2_puts("\r\nSTM32 CAN MONITOR STARTING\r\n");

    /* timer + CAN init + accept-all filter + RX interrupt + start */
    g_st_monitor = can_monitor_start(MONITOR_SILENT);
    if (g_st_monitor != OK)
    {
        uart2_puts("MONITOR START FAILED at step ");
        uart2_dec(g_monitor_step);
        halt_with(" (check wiring, power, termination)");
    }

    uart2_puts("MONITOR RUNNING\r\n");

    can_stats_init();
    uart2_puts("CAN STATISTICS INITIALIZED\r\n");

    can_stats_init();
    uart2_puts("CAN STATISTICS INITIALIZED\r\n");



    while (1)
    {
        monitor_can_error_state();

        /* drain the software ring buffer filled by the RX interrupt */
        while (can_rx_pop(&rx))
        {
            g_rx_count++;
            can_stats_update(&rx);

        if (!is_expected_can_id(&rx))
        {
            if (unexpected_frame_count < UINT32_MAX)
            {
                unexpected_frame_count++;
            }

            unexpected_last_id = rx.ID;
            unexpected_last_extended = rx.extended;

            record_security_event(
                SEC_EVENT_UNEXPECTED_ID,
                rx.time_stamps,
                &rx,
                0U,
                0U,
                0U
            );
        }
            else
            {
                /* Validate payload only for authorized CAN IDs */
                (void)validate_payload(&rx);
                validate_sequence(&rx);
            }

            //print_can_frame(&rx, g_rx_count);
        }

        process_security_log();


        /* error and bus-off status, every 250 ms */
        uint32_t t = millis();
        if ((t - last_check) >= 250U)
        {
            last_check = t;
            can_status_monitor();
        }

        //uint32_t t = millis();

    if ((t - last_stats_print) >= 1000U)
    {
        last_stats_print = t;
        print_can_statistics();
    }
    }
}