#ifndef CAN_TYPES_H
#define CAN_TYPES_H

#include<stdbool.h>
#include<stdint.h>


typedef enum STATUS{
    OK = 0 ,
    TIMEOUT,
    BUSY,
    NO_FREE_MAILBOX,
    FIFO_EMPTY,
    INVALID_PARAM,
    INVALID_LEN,
    BUS_OFF,
    CAN_ERR_NOT_INITIALISED,
    CAN_ERR_NO_FREE_MAILBOX,
    CAN_ERR_FIFO_EMPTY,
    BUFFER_FULL,
    BUFFER_EMPTY,
    BUFFER_PUSH_OK,
    BUFFER_POP_OK,
    CAN_ERR_NOT_BUS_OFF,
    CAN_ERR_AUTO_RECOVERY_ENABLED
}status;

typedef struct
{
    uint8_t transmit_error_count;
    uint8_t receive_error_count;
    uint8_t last_error_code;

    bool error_warning;
    bool error_passive;
    bool bus_off;

    uint32_t raw_esr;

} can_error_status_t;

typedef enum
{
    CAN_FILTER_MASK = 0U,
    CAN_FILTER_LIST
} can_filter_mode_t;

typedef struct
{
    uint8_t bank;             // Filter bank: 0–13
    uint8_t fifo;             // 0 or 1

    can_filter_mode_t mode;

    bool extended;            // false = 11-bit, true = 29-bit

    uint32_t id1;             // First identifier
    uint32_t id2;             // Second identifier / mask

} can_filter_config_t;

#endif