#ifndef SECURITY_LOG_H
#define SECURITY_LOG_H

#include <stdint.h>
#include <stdbool.h>

#define SECURITY_LOG_CAPACITY 64U

typedef enum
{
    SEC_EVENT_UNEXPECTED_ID = 0,
    SEC_EVENT_EARLY_FRAME,
    SEC_EVENT_LATE_FRAME,
    SEC_EVENT_PAYLOAD_MISMATCH,
    SEC_EVENT_MALFORMED_DLC,
    SEC_EVENT_DUPLICATE_SEQUENCE,
    SEC_EVENT_SKIPPED_SEQUENCE,
    SEC_EVENT_OUT_OF_ORDER,
    SEC_EVENT_ERROR_WARNING,
    SEC_EVENT_ERROR_PASSIVE,
    SEC_EVENT_BUS_OFF,
    SEC_EVENT_BUS_OFF_RECOVERY

} security_event_type_t;

typedef struct
{
    uint32_t timestamp_us;

    security_event_type_t type;

    uint32_t can_id;
    bool has_can_id;
    bool extended;

    uint32_t detail1;
    uint32_t detail2;
    uint32_t detail3;

} security_event_t;

void security_log_init(void);
bool security_log_push(const security_event_t *event);
bool security_log_pop(security_event_t *event);
uint32_t security_log_pending(void);
uint32_t security_log_dropped(void);
const char *security_log_event_name(security_event_type_t type);

#endif