#include "sporadic_replenishment.h"

void sporadic_replenishment_init(SporadicReplenishmentQueue *queue, uint8_t capacity)
{
    *queue = (SporadicReplenishmentQueue){.capacity = capacity};
}

void sporadic_replenishment_insert(SporadicReplenishmentQueue *queue,
                                  uint32_t now, uint32_t due, uint32_t amount)
{
    uint8_t index = 0u;
    const uint32_t offset = due - now;

    while (index < queue->count && queue->entries[index].due - now < offset) {
        ++index;
    }

    queue->pending_budget += amount;
    if (index < queue->count && queue->entries[index].due == due) {
        queue->entries[index].amount += amount;
    } else if (queue->count == queue->capacity) {
        /* Delay the earlier cohort so neither cohort gets credit ahead of time. */
        SporadicReplenishment *latest = &queue->entries[queue->count - 1u];

        if (index == queue->count) {
            latest->due = due;
        }
        latest->amount += amount;
        ++queue->delayed_merges;
    } else {
        for (uint8_t pos = queue->count; pos > index; --pos) {
            queue->entries[pos] = queue->entries[pos - 1u];
        }
        queue->entries[index] = (SporadicReplenishment){.due = due, .amount = amount};
        ++queue->count;
    }
}

uint32_t sporadic_replenishment_take_due(SporadicReplenishmentQueue *queue, uint32_t now)
{
    uint32_t amount = 0u;
    uint8_t consumed = 0u;

    while (consumed < queue->count && sporadic_time_reached(now, queue->entries[consumed].due)) {
        amount += queue->entries[consumed].amount;
        ++consumed;
    }
    if (consumed != 0u) {
        queue->count -= consumed;
        for (uint8_t index = 0u; index < queue->count; ++index) {
            queue->entries[index] = queue->entries[index + consumed];
        }
        queue->pending_budget -= amount;
    }
    return amount;
}

bool sporadic_replenishment_next(const SporadicReplenishmentQueue *queue, uint32_t *due)
{
    if (queue->count == 0u) {
        return false;
    }
    *due = queue->entries[0].due;
    return true;
}
