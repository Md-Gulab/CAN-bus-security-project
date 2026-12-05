
#ifndef CAN_STATS_H
#define CAN_STATS_H

#include <stdint.h>
#include <stdbool.h>
#include "can.h"

#define CAN_STATS_MAX_IDS 16U
#define CAN_STATS_BASELINE_SAMPLES 100U
#define CAN_STATS_TIMING_TOLERANCE_PERCENT 20U

typedef struct
{
    bool     valid;
    bool     extended;

    uint32_t id;
    uint8_t  last_dlc;

    uint64_t frame_count;

    uint32_t first_seen_us;       // TIM2 timestamp, diagnostic
    uint32_t last_seen_us;        // TIM2 timestamp, diagnostic
    uint16_t last_can_timestamp;  // bxCAN hardware timestamp

    uint32_t min_interval_us;
    uint32_t max_interval_us;

    uint64_t interval_sum_us;
    uint64_t interval_count;

    // Timing baseline learning 
    uint64_t baseline_sum_us;
    uint32_t baseline_period_us;
    uint16_t baseline_sample_count;
    bool     baseline_ready;
    
    // Timing anomaly counters
    uint32_t early_anomaly_count;
    uint32_t late_anomaly_count;

} can_id_stats_t;

/* Reset all statistics */
void can_stats_init(void);

/* Update statistics using one received frame.
 * Returns false if the table is full.
 */
bool can_stats_update(const frame_t *frame);

/* Number of IDs currently being tracked */
uint8_t can_stats_get_count(void);

/* Get statistics for a table entry; NULL if invalid */
const can_id_stats_t *can_stats_get(uint8_t index);

/* Number of frames/IDs rejected because the table was full */
uint32_t can_stats_get_table_full_count(void);

extern volatile uint32_t g_stats_update_calls;
extern volatile uint32_t g_stats_allocation_failures;
extern volatile uint32_t g_stats_successful_updates;

#endif
