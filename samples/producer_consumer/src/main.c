/*
 * Copyright (c) 2026 The safety-toolbox contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * producer_consumer - two threads sharing one protected struct.
 *
 * The mutex inside a safe container (the container lock) exists for this
 * scenario. A producer thread changes a struct with several fields and an
 * *internal invariant* (sum == x + y). At the same time, a consumer thread
 * reads the struct.
 *
 * Every mutation runs under the container lock: SAFE_UPDATE holds it for the
 * full read-modify-write. Every read (SAFE_READ) verifies and copies under the
 * same lock. Thus the consumer can never see a torn, half-updated struct.
 * Each snapshot that it gets is internally consistent, and its integrity tag
 * (CRC) is valid.
 *
 * To make this guarantee visible, the producer intentionally writes the fields
 * one at a time *inside* the transaction. It yields between the writes, so the
 * window for a race is wide. Without serialization, a reader can often see
 * sum != x + y. With the safe container, a reader never sees it. The consumer
 * counts each invariant violation. If the count is not zero, the run FAILs.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <safe_data/safe_data.h>

LOG_MODULE_REGISTER(producer_consumer, LOG_LEVEL_INF);

/* Internal invariant that the consumer uses: sum == x + y, and all three fields
 * belong to the same generation (seq).
 */
struct shared {
	uint32_t seq;
	uint32_t x;
	uint32_t y;
	uint32_t sum;
};

SAFE_CONTAINER_DEFINE(safe_shared, struct shared);
static struct safe_shared shr;

#define ITERATIONS 2000

/* Statistics that the consumer reports back to main. */
static atomic_t reads_done;
static atomic_t invariant_breaks;

#define STACK_SIZE 2048
#define PRODUCER_PRIO 5
#define CONSUMER_PRIO 5

static K_THREAD_STACK_DEFINE(producer_stack, STACK_SIZE);
static K_THREAD_STACK_DEFINE(consumer_stack, STACK_SIZE);
static struct k_thread producer_thread;
static struct k_thread consumer_thread;

/*
 * Mutator that runs while SAFE_UPDATE holds the lock. It writes the three
 * dependent fields one at a time and yields between them. Thus the struct is
 * temporarily inconsistent (sum != x + y) *inside* this function. But the lock
 * guarantees that no reader can see this intermediate state.
 */
static int advance(void *payload, void *user)
{
	struct shared *s = payload;
	uint32_t n = ++s->seq;

	ARG_UNUSED(user);

	s->x = n;
	k_yield();          /* make the inconsistency window wider on purpose */
	s->y = n * 10U;
	k_yield();
	s->sum = s->x + s->y;
	return 0;
}

static void producer_fn(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	for (int i = 0; i < ITERATIONS; i++) {
		(void)SAFE_UPDATE(&shr, advance, NULL);
		k_yield();
	}
}

static void consumer_fn(void *a, void *b, void *c)
{
	struct shared snap;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	for (int i = 0; i < ITERATIONS; i++) {
		if (SAFE_READ(&shr, &snap) == 0) {
			/* The purpose of the sample: this snapshot must be
			 * internally consistent, never a torn write.
			 */
			if (snap.sum != snap.x + snap.y) {
				atomic_inc(&invariant_breaks);
			}
			atomic_inc(&reads_done);
		}
		k_yield();
	}
}

int main(void)
{
	struct shared init = { 0 };
	struct shared final_snap;
	long breaks;

	LOG_INF("=== Safe API: producer_consumer (two threads, one struct) ===");

	SAFE_INIT(&shr);
	(void)SAFE_WRITE(&shr, &init);

	k_thread_create(&producer_thread, producer_stack, STACK_SIZE,
			producer_fn, NULL, NULL, NULL,
			PRODUCER_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&producer_thread, "producer");

	k_thread_create(&consumer_thread, consumer_stack, STACK_SIZE,
			consumer_fn, NULL, NULL, NULL,
			CONSUMER_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&consumer_thread, "consumer");

	k_thread_join(&producer_thread, K_FOREVER);
	k_thread_join(&consumer_thread, K_FOREVER);

	(void)SAFE_READ(&shr, &final_snap);
	breaks = atomic_get(&invariant_breaks);

	LOG_INF("producer ran %d transactions; final seq=%u x=%u y=%u sum=%u",
		ITERATIONS, final_snap.seq, final_snap.x, final_snap.y,
		final_snap.sum);
	LOG_INF("consumer validated %ld snapshots", atomic_get(&reads_done));

	if (breaks == 0) {
		LOG_INF("invariant (sum == x + y) held on every snapshot -> "
			"the lock serialised all access; no torn reads");
		LOG_INF("=== done: PASS ===");
		return 0;
	}

	LOG_ERR("invariant broken on %ld snapshots -> a torn update leaked",
		breaks);
	LOG_ERR("=== done: FAIL ===");
	return 1;
}
