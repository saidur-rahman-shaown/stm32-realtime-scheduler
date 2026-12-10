#ifndef SPORADIC_REPLENISHMENT_H
#define SPORADIC_REPLENISHMENT_H

#include <stdbool.h>
#include <stdint.h>

#define SPORADIC_TIME_HALF_RANGE UINT32_C(0x80000000)
#define SPORADIC_REPLENISHMENT_MAX 16u

typedef struct {
    uint32_t due;
    uint32_t amount;
} SporadicReplenishment;

typedef struct {
    SporadicReplenishment entries[SPORADIC_REPLENISHMENT_MAX];
    uint32_t pending_budget;
    uint32_t delayed_merges;
    uint8_t count;
    uint8_t capacity;
} SporadicReplenishmentQueue;

static inline bool sporadic_time_reached(uint32_t now, uint32_t due)
{
    return now - due < SPORADIC_TIME_HALF_RANGE;
}

/* Initialize with 1 <= capacity <= SPORADIC_REPLENISHMENT_MAX. */
void sporadic_replenishment_init(SporadicReplenishmentQueue *queue, uint8_t capacity);

/* After draining through now, insert a positive amount due at or after now.
 * All offsets must be below the half range and the total must fit uint32_t.
 */
void sporadic_replenishment_insert(SporadicReplenishmentQueue *queue,
                                  uint32_t now, uint32_t due, uint32_t amount);
uint32_t sporadic_replenishment_take_due(SporadicReplenishmentQueue *queue, uint32_t now);
bool sporadic_replenishment_next(const SporadicReplenishmentQueue *queue, uint32_t *due);

#endif
