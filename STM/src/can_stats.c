
#include "can_stats.h"
#include <stddef.h>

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
        s_id_stats[i].valid           = false;
        s_id_stats[i].extended        = false;
        s_id_stats[i].id              = 0U;
        s_id_stats[i].last_dlc        = 0U;
        s_id_stats[i].frame_count     = 0U;
        s_id_stats[i].first_seen_us   = 0U;
        s_id_stats[i].last_seen_us    = 0U;
        s_id_stats[i].min_interval_us = UINT32_MAX;
        s_id_stats[i].max_interval_us = 0U;
        s_id_stats[i].interval_sum_us = 0U;
        s_id_stats[i].interval_count  = 0U;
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


static can_id_stats_t *allocate_id(uint32_t id, bool extended)
{
    for (uint8_t i = 0U; i < CAN_STATS_MAX_IDS; i++)
    {
        if (!s_id_stats[i].valid)
        {
            can_id_stats_t *entry = &s_id_stats[i];

            entry->valid           = true;
            entry->extended        = extended;
            entry->id              = id;
            entry->last_dlc        = 0U;
            entry->frame_count     = 0U;
            entry->first_seen_us   = 0U;
            entry->last_seen_us    = 0U;
            entry->min_interval_us = UINT32_MAX;
            entry->max_interval_us = 0U;
            entry->interval_sum_us = 0U;
            entry->interval_count  = 0U;

            s_tracked_count++;

            return entry;
        }
    }

    s_table_full_count++;
    return NULL;
}


bool can_stats_update(const frame_t *frame)
{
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

    if (entry != NULL && entry->frame_count == 0U)
    {
        /* First frame for this CAN ID */
    }

    uint32_t now = frame->time_stamps;

    /* First frame for this CAN ID */
    if (entry->frame_count == 0U)
    {
        entry->first_seen_us = now;
        entry->last_seen_us  = now;
        entry->last_dlc      = frame->len;
        entry->frame_count   = 1U;

        g_stats_successful_updates++;
        return true;
    }

    /*
     * Unsigned subtraction handles the 32-bit timer rollover,
     * provided the interval is shorter than one full timer period.
     */
    uint32_t delta = now - entry->last_seen_us;

    if (delta < entry->min_interval_us)
    {
        entry->min_interval_us = delta;
    }

    if (delta > entry->max_interval_us)
    {
        entry->max_interval_us = delta;
    }

    entry->interval_sum_us += delta;
    entry->interval_count++;

    entry->last_seen_us = now;
    entry->last_dlc     = frame->len;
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
