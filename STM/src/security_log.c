#include "security_log.h"
#include <stddef.h>

#define SECURITY_LOG_MASK (SECURITY_LOG_CAPACITY - 1U)

#if ((SECURITY_LOG_CAPACITY == 0U) || \
    ((SECURITY_LOG_CAPACITY & SECURITY_LOG_MASK) != 0U))
#error "Security log capacity must be a power of two"
#endif

static security_event_t log_buffer[SECURITY_LOG_CAPACITY];

static uint32_t log_head = 0U;
static uint32_t log_tail = 0U;
static uint32_t dropped_events = 0U;


void security_log_init(void)
{
    log_head = 0U;
    log_tail = 0U;
    dropped_events = 0U;
}


bool security_log_push(const security_event_t *event)
{
    if (event == NULL)
    {
        return false;
    }

    if ((log_head - log_tail) >= SECURITY_LOG_CAPACITY)
    {
        if (dropped_events < UINT32_MAX)
        {
            dropped_events++;
        }

        return false;
    }

    log_buffer[log_head & SECURITY_LOG_MASK] = *event;

    log_head++;

    return true;
}


bool security_log_pop(security_event_t *event)
{
    if (event == NULL)
    {
        return false;
    }

    if (log_head == log_tail)
    {
        return false;
    }

    *event = log_buffer[log_tail & SECURITY_LOG_MASK];

    log_tail++;

    return true;
}


uint32_t security_log_pending(void)
{
    return log_head - log_tail;
}


uint32_t security_log_dropped(void)
{
    return dropped_events;
}

const char *security_log_event_name(security_event_type_t type)
{
    switch (type)
    {
        case SEC_EVENT_UNEXPECTED_ID:
            return "UNEXPECTED_ID";

        case SEC_EVENT_EARLY_FRAME:
            return "EARLY_FRAME";

        case SEC_EVENT_LATE_FRAME:
            return "LATE_FRAME";

        case SEC_EVENT_PAYLOAD_MISMATCH:
            return "PAYLOAD_MISMATCH";

        case SEC_EVENT_MALFORMED_DLC:
            return "MALFORMED_DLC";

        case SEC_EVENT_DUPLICATE_SEQUENCE:
            return "DUPLICATE_SEQUENCE";

        case SEC_EVENT_SKIPPED_SEQUENCE:
            return "SKIPPED_SEQUENCE";

        case SEC_EVENT_OUT_OF_ORDER:
            return "OUT_OF_ORDER";

        case SEC_EVENT_ERROR_WARNING:
            return "ERROR_WARNING";

        case SEC_EVENT_ERROR_PASSIVE:
            return "ERROR_PASSIVE";

        case SEC_EVENT_BUS_OFF:
            return "BUS_OFF";

        case SEC_EVENT_BUS_OFF_RECOVERY:
            return "BUS_OFF_RECOVERY";

        default:
            return "UNKNOWN_EVENT";
    }
}