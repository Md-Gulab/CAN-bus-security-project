
#include "can_stats.h"
#include <stddef.h>
#include "security_log.h"

static can_id_stats_t s_id_stats[CAN_STATS_MAX_IDS];

static uint8_t  s_tracked_count = 0U;
static uint32_t s_table_full_count = 0U;

volatile uint32_t g_stats_update_calls = 0U;
volatile uint32_t g_stats_allocation_failures = 0U;
volatile uint32_t g_stats_successful_updates = 0U;


void can_stats_init(void)
{
    for (uint8_t i = 0U; i < CAN_STATS_MAX_IDS; i++)
    {
        s_id_stats[i].valid                 = false;
        s_id_stats[i].extended              = false;
        s_id_stats[i].id                    = 0U;
        s_id_stats[i].last_dlc              = 0U;
        s_id_stats[i].frame_count           = 0U;
        s_id_stats[i].first_seen_us         = 0U;
        s_id_stats[i].last_seen_us          = 0U;
        s_id_stats[i].last_can_timestamp    = 0U;
        s_id_stats[i].min_interval_us       = UINT32_MAX;
        s_id_stats[i].max_interval_us       = 0U;
        s_id_stats[i].interval_sum_us       = 0U;
        s_id_stats[i].interval_count        = 0U;
        s_id_stats[i].baseline_sum_us       = 0U;
        s_id_stats[i].baseline_period_us    = 0U;
        s_id_stats[i].baseline_sample_count = 0U;
        s_id_stats[i].baseline_ready        = false;
        s_id_stats[i].early_anomaly_count   = 0U;
        s_id_stats[i].late_anomaly_count    = 0U;
    }

    s_tracked_count = 0U;
    s_table_full_count = 0U;
}


static can_id_stats_t *find_id(uint32_t id, bool extended)
{
    for (uint8_t i = 0U; i < CAN_STATS_MAX_IDS; i++)
    {
        if (s_id_stats[i].valid &&
            s_id_stats[i].id == id &&
            s_id_stats[i].extended == extended)
        {
            return &s_id_stats[i];
        }
    }

    return NULL;
}

static void log_timing_event(
    security_event_type_t type,
    const frame_t *frame,
    uint32_t interval,
    uint32_t baseline,
    uint32_t threshold)
{
    security_event_t event = {0};

    event.timestamp_us = frame->time_stamps;
    event.type = type;
    event.can_id = frame->ID;
    event.has_can_id = true;
    event.extended = frame->extended;

    event.detail1 = interval;
    event.detail2 = baseline;
    event.detail3 = threshold;

    (void)security_log_push(&event);
}


static can_id_stats_t *allocate_id(uint32_t id, bool extended)
{
    for (uint8_t i = 0U; i < CAN_STATS_MAX_IDS; i++)
    {
        if (!s_id_stats[i].valid)
        {
            can_id_stats_t *entry = &s_id_stats[i];

            entry->valid                = true;
            entry->extended             = extended;
            entry->id                   = id;
            entry->last_dlc             = 0U;
            entry->frame_count          = 0U;
            entry->first_seen_us        = 0U;
            entry->last_seen_us         = 0U;
            entry->last_can_timestamp   = 0U;
            entry->min_interval_us      = UINT32_MAX;
            entry->max_interval_us      = 0U;
            entry->interval_sum_us      = 0U;
            entry->interval_count       = 0U;

            s_tracked_count++;

            entry->baseline_sum_us       = 0U;
            entry->baseline_period_us    = 0U;
            entry->baseline_sample_count = 0U;
            entry->baseline_ready        = false;
            entry->early_anomaly_count   = 0U;
            entry->late_anomaly_count    = 0U;

            return entry;
        }
    }

    s_table_full_count++;
    return NULL;
}



bool can_stats_update(const frame_t *frame){
    g_stats_update_calls++;

    if (frame == NULL || frame->len > 8U)
    {
        g_stats_allocation_failures++;
        return false;
    }

    can_id_stats_t *entry = find_id(frame->ID, frame->extended);

    if (entry == NULL)
    {
        entry = allocate_id(frame->ID, frame->extended);

        if (entry == NULL)
        {
            return false;
        }
    }

    uint32_t sw_now = frame->time_stamps;

    /* First frame for this CAN ID */
    if (entry->frame_count == 0U)
    {
        entry->first_seen_us       = sw_now;
        entry->last_seen_us        = sw_now;
        entry->last_can_timestamp = frame->can_timestamp;

        entry->last_dlc    = frame->len;
        entry->frame_count = 1U;

        g_stats_successful_updates++;

        return true;
    }

    /*
     * Calculate interval using bxCAN hardware timestamp.
     *
     * Hardware timestamp:
     * 16-bit counter, 2 us per tick at 500 kbit/s.
     *
     * Unsigned 16-bit subtraction handles rollover.
     */
    uint16_t delta_ticks =
        (uint16_t)(frame->can_timestamp - entry->last_can_timestamp);

    uint32_t delta_us = (uint32_t)delta_ticks * 2U;

    /* Update minimum interval */
    if (delta_us < entry->min_interval_us)
    {
        entry->min_interval_us = delta_us;
    }

    /* Update maximum interval */
    if (delta_us > entry->max_interval_us)
    {
        entry->max_interval_us = delta_us;
    }

    /* Update average interval accumulators */
    entry->interval_sum_us += delta_us;
    entry->interval_count++;

            /*
        * Learn normal transmission period.
        * Collect the first 100 valid intervals for this CAN ID.
        */
        if (!entry->baseline_ready)
        {
            /*
            * Learn normal transmission period.
            * Collect the first 100 intervals for this CAN ID.
            */
            entry->baseline_sum_us += delta_us;
            entry->baseline_sample_count++;

            if (entry->baseline_sample_count >= CAN_STATS_BASELINE_SAMPLES)
            {
                entry->baseline_period_us =
                    (uint32_t)(entry->baseline_sum_us /
                            entry->baseline_sample_count);

                entry->baseline_ready = true;
            }
        }
        else
        {
            /*
            * Timing anomaly detection.
            * Compare incoming interval against learned baseline.
            */
            uint32_t early_limit =
                (uint32_t)(((uint64_t)entry->baseline_period_us *
                            (100U - CAN_STATS_TIMING_TOLERANCE_PERCENT)) / 100U);

            uint32_t late_limit =
                (uint32_t)(((uint64_t)entry->baseline_period_us *
                            (100U + CAN_STATS_TIMING_TOLERANCE_PERCENT)) / 100U);

if (delta_us < early_limit)
{
    if (entry->early_anomaly_count < UINT32_MAX)
    {
        entry->early_anomaly_count++;
    }

    log_timing_event(
        SEC_EVENT_EARLY_FRAME,
        frame,
        delta_us,
        entry->baseline_period_us,
        early_limit
    );
}
        else if (delta_us > late_limit)
        {
            if (entry->late_anomaly_count < UINT32_MAX)
            {
                entry->late_anomaly_count++;
            }

            log_timing_event(
                SEC_EVENT_LATE_FRAME,
                frame,
                delta_us,
                entry->baseline_period_us,
                late_limit
            );
        }
        }

    /* Update previous timestamps */
    entry->last_can_timestamp = frame->can_timestamp;
    entry->last_seen_us        = sw_now;

    entry->last_dlc = frame->len;
    entry->frame_count++;

    return true;
}



uint8_t can_stats_get_count(void)
{
    return s_tracked_count;
}


const can_id_stats_t *can_stats_get(uint8_t index)
{
    if (index >= CAN_STATS_MAX_IDS || !s_id_stats[index].valid)
    {
        return NULL;
    }

    return &s_id_stats[index];
}


uint32_t can_stats_get_table_full_count(void)
{
    return s_table_full_count;
}
