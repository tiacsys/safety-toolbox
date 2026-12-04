/*
 * Copyright (c) 2026 The safety-toolbox contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Unit tests for the Safe Data API. The build sets
 * CONFIG_SAFE_DATA_REDUNDANT=y, so the tests run the recovery paths.
 * IS_ENABLED() guards the assertions that need the shadow copy.
 */

#include <zephyr/ztest.h>
#include <string.h>

#include <safe_data/safe_data.h>

struct payload {
	uint32_t a;
	uint16_t b;
	uint8_t  c;
};

SAFE_CONTAINER_DEFINE(safe_payload, struct payload);

static struct safe_payload sp;

static void reset_to(uint32_t a, uint16_t b, uint8_t c)
{
	struct payload v = { .a = a, .b = b, .c = c };

	zassert_ok(SAFE_INIT(&sp));
	zassert_ok(SAFE_WRITE(&sp, &v));
}

/**
 * @brief Init seals the payload and verification passes
 *
 * SAFE_INIT seals the newly written payload. SAFE_VERIFY on the unchanged
 * container returns 0.
 *
 * @testid{TC_SAFE_DATA_INIT_AND_VERIFY}
 * @verifies SD-REQ-001
 * @verifies SD-REQ-003
 * @active
 */
ZTEST(safe_data, test_init_and_verify)
{
	reset_to(1, 2, 3);
	zassert_ok(SAFE_VERIFY(&sp), "freshly sealed data must verify");
}

/**
 * @brief Read returns the sealed value
 *
 * SAFE_READ verifies the container. Then it returns a bit-exact copy of the
 * value that SAFE_WRITE wrote.
 *
 * @testid{TC_SAFE_DATA_READ_ROUNDTRIP}
 * @verifies SD-REQ-005
 * @verifies SD-REQ-006
 * @active
 */
ZTEST(safe_data, test_read_roundtrip)
{
	struct payload out;

	reset_to(0xDEADBEEF, 0xCAFE, 0x42);
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 0xDEADBEEF);
	zassert_equal(out.b, 0xCAFE);
	zassert_equal(out.c, 0x42);
}

/**
 * @brief Write replaces the payload and reseals
 *
 * After SAFE_WRITE, the container passes verification and the next read returns
 * the new value. A write can never leave a stale integrity tag (CRC).
 *
 * Status obsolete (a demonstration of the status handling):
 * TC_SAFE_DATA_READ_ROUNDTRIP replaces this test. That test verifies the
 * resealed write through a read that verifies the container. The test still
 * runs.
 *
 * @testid{TC_SAFE_DATA_WRITE_RESEALS}
 * @verifies SD-REQ-006
 * @obsolete
 */
ZTEST(safe_data, test_write_reseals)
{
	struct payload v = { .a = 7, .b = 8, .c = 9 };
	struct payload out;

	reset_to(0, 0, 0);
	zassert_ok(SAFE_WRITE(&sp, &v));
	zassert_ok(SAFE_VERIFY(&sp));
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 7);
}

static int mut_add(void *payload, void *user)
{
	struct payload *p = payload;

	p->a += *(uint32_t *)user;
	return 0;
}

static int mut_abort(void *payload, void *user)
{
	struct payload *p = payload;

	ARG_UNUSED(user);
	/* The abort must roll this back logically and not reseal the tag. */
	p->a = 0xFFFFFFFF;
	return -ERANGE;
}

/**
 * @brief Update commits a mutator transaction
 *
 * SAFE_UPDATE runs the mutator while it holds the container lock. If the
 * mutator returns zero, SAFE_UPDATE reseals the container. The next read sees
 * the committed value.
 *
 * @testid{TC_SAFE_DATA_UPDATE_COMMITS}
 * @verifies SD-REQ-007
 * @active
 */
ZTEST(safe_data, test_update_commits)
{
	uint32_t delta = 5;
	struct payload out;

	reset_to(10, 0, 0);
	zassert_ok(SAFE_UPDATE(&sp, mut_add, &delta));
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 15);
}

/**
 * @brief Aborted update leaves a consistent container
 *
 * If the mutator returns a negative errno, the transaction aborts. With the
 * shadow copy, the abort rolls the payload back to the value before the update.
 * Without the shadow copy, the tag is not resealed, so the partial write is
 * detectable.
 *
 * @testid{TC_SAFE_DATA_UPDATE_ABORT_KEEPS_INTEGRITY}
 * @verifies SD-REQ-007
 * @active
 */
ZTEST(safe_data, test_update_abort_keeps_integrity)
{
	int ret;

	struct payload out;

	reset_to(10, 0, 0);
	ret = SAFE_UPDATE(&sp, mut_abort, NULL);
	zassert_equal(ret, -ERANGE, "mutator's error must propagate");

	/* The mutator set a to 0xFFFFFFFF and then aborted. With the shadow
	 * copy, the transaction rolls the payload back. As a result, the
	 * container passes verification.
	 */
	if (IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		zassert_ok(SAFE_VERIFY(&sp), "abort must roll back cleanly");
		zassert_ok(SAFE_READ(&sp, &out));
		zassert_equal(out.a, 10, "payload must be the pre-update value");
	} else {
		/* No rollback buffer: the partial write is detectable. */
		zassert_equal(SAFE_VERIFY(&sp), -EILSEQ);
	}
}

/**
 * @brief SAFE_SECTION reseals at scope exit
 *
 * Code in a SAFE_SECTION block changes the payload through the typed pointer.
 * At the normal exit from the scope, SAFE_SECTION seals these changes
 * automatically. The next read sees the changes.
 *
 * @testid{TC_SAFE_DATA_SECTION_SCOPE}
 * @verifies SD-REQ-021
 * @kconfig_depends{CONFIG_SAFE_DATA_GNU_EXTENSIONS}
 * @active
 */
ZTEST(safe_data, test_section_scope)
{
#if defined(CONFIG_SAFE_DATA_GNU_EXTENSIONS)
	struct payload out;

	reset_to(1, 0, 0);
	SAFE_SECTION(&sp, p) {
		p->a += 100;
		p->c = 0xAB;
	}
	zassert_ok(SAFE_VERIFY(&sp), "section must reseal on exit");
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 101);
	zassert_equal(out.c, 0xAB);
#else
	ztest_test_skip(); /* SAFE_SECTION not in the configured API surface */
#endif
}

/**
 * @brief SAFE_SECTION releases the container lock exactly once
 *
 * The test takes the container lock before each section. The container lock
 * is a recursive mutex, so the section can take it again. The section must
 * release the lock exactly once: at the normal exit from the block, and at an
 * exit with `continue` or `break`. After each section, the test thread must
 * still hold the outer lock, with a lock count of 1. An additional release in
 * the section also releases the outer lock, and the test detects this.
 *
 * @testid{TC_SAFE_DATA_SECTION_UNLOCKS_ONCE}
 * @verifies SD-REQ-021
 * @kconfig_depends{CONFIG_SAFE_DATA_GNU_EXTENSIONS}
 * @kconfig_depends{CONFIG_SAFE_DATA_LOCKING}
 * @active
 */
ZTEST(safe_data, test_section_unlocks_once)
{
#if defined(CONFIG_SAFE_DATA_GNU_EXTENSIONS) && defined(CONFIG_SAFE_DATA_LOCKING)
	struct k_mutex *lock = &sp._lock;
	struct payload out;
	bool ran = false;

	reset_to(1, 0, 0);
	zassert_ok(k_mutex_lock(lock, K_NO_WAIT));

	/* Normal exit from the block. */
	SAFE_SECTION(&sp, p) {
		p->a += 1;
		ran = true;
	}
	zassert_true(ran, "the block must run");
	zassert_equal_ptr(lock->owner, k_current_get(),
			  "normal exit: the outer lock must still be held");
	zassert_equal(lock->lock_count, 1,
		      "normal exit: the section must unlock exactly once");

	/* Exit with continue. */
	SAFE_SECTION(&sp, p) {
		p->a += 1;
		continue;
	}
	zassert_equal_ptr(lock->owner, k_current_get(),
			  "continue: the outer lock must still be held");
	zassert_equal(lock->lock_count, 1,
		      "continue: the section must unlock exactly once");

	/* Exit with break. */
	SAFE_SECTION(&sp, p) {
		p->a += 1;
		break;
	}
	zassert_equal_ptr(lock->owner, k_current_get(),
			  "break: the outer lock must still be held");
	zassert_equal(lock->lock_count, 1,
		      "break: the section must unlock exactly once");

	zassert_ok(k_mutex_unlock(lock));
	zassert_is_null(lock->owner, "the container lock must be free");

	/* All three sections resealed their changes. */
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 4);
#else
	ztest_test_skip(); /* SAFE_SECTION or locking not configured */
#endif
}

/**
 * @brief Verification detects payload corruption and is pure
 *
 * SAFE_VERIFY detects out-of-band corruption of the payload. It does not change
 * the payload (pure check). With the shadow copy, the next locked read repairs
 * the payload and reseals it. Without the shadow copy, the fault is
 * unrecoverable.
 *
 * @testid{TC_SAFE_DATA_DETECTS_CORRUPTION}
 * @verifies SD-REQ-003
 * @verifies SD-REQ-009
 * @active
 */
ZTEST(safe_data, test_detects_corruption)
{
	reset_to(100, 200, 30);

	/* Corrupt the live payload directly, not through the API. */
	sp.payload.a = 0x12345678;

	if (IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		/* The shadow copy is still correct, so the corruption is
		 * recoverable. SAFE_VERIFY is PURE: it must not repair
		 * anything.
		 */
		struct payload out;

		zassert_equal(SAFE_VERIFY(&sp), SAFE_DATA_RECOVERED);
		zassert_equal(sp.payload.a, 0x12345678,
			      "verify must not modify the payload");

		/* The locked read repairs and reseals the payload in place. */
		zassert_ok(SAFE_READ(&sp, &out));
		zassert_equal(out.a, 100, "payload must be restored from shadow");
		zassert_equal(sp.payload.a, 100);
	} else {
		zassert_equal(SAFE_VERIFY(&sp), -EILSEQ);
	}
}

/**
 * @brief verify_repair restores the payload in place
 *
 * safe_data_verify_repair() restores a corrupted payload in place from the
 * shadow copy. The caller must hold the container lock. After the repair, the
 * container passes verification.
 *
 * @testid{TC_SAFE_DATA_VERIFY_REPAIR_FIXES_IN_PLACE}
 * @verifies SD-REQ-004
 * @verifies SD-REQ-009
 * @kconfig_depends{CONFIG_SAFE_DATA_REDUNDANT}
 * @active
 */
ZTEST(safe_data, test_verify_repair_fixes_in_place)
{
	if (!IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		ztest_test_skip(); /* repair requires the shadow copy */
	}

	reset_to(100, 200, 30);
	sp.payload.a = 0x12345678;

	/* verify_repair restores the payload. Here, the single test thread
	 * gives the external mutual exclusion. The tag stays stale until the
	 * container is resealed.
	 */
	zassert_equal(safe_data_verify_repair(&sp.payload, sizeof(sp.payload),
					      sp._crc, _SAFE_SHADOW(&sp)),
		      SAFE_DATA_RECOVERED);
	zassert_equal(sp.payload.a, 100, "repair must restore the payload");
	/* The restored payload matches the stored tag again. */
	zassert_ok(SAFE_VERIFY(&sp));
}

/**
 * @brief Unchecked commit reseals an external modification
 *
 * After an audited direct modification of the storage, SAFE_COMMIT reseals the
 * current payload. SAFE_COMMIT is available only with
 * CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT.
 *
 * @testid{TC_SAFE_DATA_COMMIT_RESEALS_EXTERNAL_WRITE}
 * @verifies SD-REQ-022
 * @kconfig_depends{CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT}
 * @active
 */
ZTEST(safe_data, test_commit_reseals_external_write)
{
#if !defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)
	ztest_test_skip(); /* SAFE_COMMIT not in the configured API surface */
#else
	struct payload out;

	reset_to(1, 2, 3);

	/* Modify the storage directly, as an audited low-level path can do.
	 * Then SAFE_COMMIT reseals the new payload: it computes a new tag and
	 * refreshes the shadow copy. SAFE_COMMIT does not verify first. Thus
	 * this step works the same with or without the shadow copy.
	 */
	sp.payload.a = 77;
	zassert_ok(SAFE_COMMIT(&sp));
	zassert_ok(SAFE_VERIFY(&sp), "commit must reseal over current contents");
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 77);
#endif /* CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT */
}

/**
 * @brief Stale tag with a consistent payload recovers
 *
 * If only the stored tag is corrupted and the payload and shadow copy agree,
 * the fault is recoverable. A locked read then reseals the tag, so the
 * recovery is durable.
 *
 * Status draft (a demonstration of the status handling):
 * TC_SAFE_DATA_DETECTS_CORRUPTION and TC_SAFE_DATA_VERIFY_REPAIR_FIXES_IN_PLACE
 * also verify SD-REQ-009. The test still runs.
 *
 * @testid{TC_SAFE_DATA_STALE_TAG_RECOVERS}
 * @verifies SD-REQ-009
 * @kconfig_depends{CONFIG_SAFE_DATA_REDUNDANT}
 * @draft
 */
ZTEST(safe_data, test_stale_tag_recovers)
{
	struct payload out;

	if (!IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		ztest_test_skip(); /* recovery requires the shadow copy */
	}

	reset_to(5, 6, 7);

	/* Corrupt ONLY the stored tag. The payload and the shadow copy stay
	 * consistent. verify() must find that the payload itself is correct
	 * and report RECOVERED.
	 */
	sp._crc ^= 0xA5A5A5A5u;
	zassert_equal(SAFE_VERIFY(&sp), SAFE_DATA_RECOVERED,
		      "consistent data with a stale tag must be recoverable");

	/* A read makes the recovery durable (reseals the tag). */
	zassert_ok(SAFE_READ(&sp, &out));
	zassert_equal(out.a, 5);
	zassert_ok(SAFE_VERIFY(&sp), "tag must be resealed after recovery");
}

/**
 * @brief Double fault is unrecoverable
 *
 * Inconsistent corruption of the payload AND the shadow copy leaves no copy
 * that the API can trust. Verification returns -EILSEQ.
 *
 * @testid{TC_SAFE_DATA_DOUBLE_FAULT_UNRECOVERABLE}
 * @verifies SD-REQ-010
 * @kconfig_depends{CONFIG_SAFE_DATA_REDUNDANT}
 * @active
 */
ZTEST(safe_data, test_double_fault_unrecoverable)
{
	/* The shadow field exists only in builds with redundancy. Thus a
	 * compile-time guard must enclose this test body. With a runtime skip,
	 * the compiler still compiles the sp._shadow reference.
	 */
#if CONFIG_SAFE_DATA_REDUNDANT
	reset_to(9, 9, 9);

	/* Corrupt the payload AND the shadow copy inconsistently. Then the API
	 * cannot trust either copy, and the fault is unrecoverable.
	 */
	sp.payload.a = 0x11111111u;
	sp._shadow[0] ^= 0xAAu;
	zassert_equal(SAFE_VERIFY(&sp), -EILSEQ,
		      "a double fault must be reported as unrecoverable");
#else
	ztest_test_skip(); /* the double-fault path needs a shadow copy */
#endif
}

static int mut_noop(void *payload, void *user)
{
	ARG_UNUSED(payload);
	ARG_UNUSED(user);
	return 0;
}

/**
 * @brief The API rejects NULL and zero-size arguments
 *
 * Every API entry point returns -EINVAL for a missing required pointer or a
 * zero-length payload. A NULL lock is legal, because locking is optional. The
 * test calls each entry point once for each required pointer and once with a
 * zero length. The test also calls the locked entry points with a NULL lock
 * and valid arguments. These calls must succeed.
 *
 * @testid{TC_SAFE_DATA_NULL_ARGS}
 * @verifies SD-REQ-002
 * @active
 */
ZTEST(safe_data, test_null_args)
{
	uint32_t crc = 0;
	uint8_t buf[4] = {0};
	uint8_t in[4] = {1, 2, 3, 4};
	uint8_t out[4] = {0};
	const size_t n = sizeof(buf);

	/* init: payload and crc required, len > 0. init accepts a NULL lock. */
	zassert_equal(safe_data_init(NULL, NULL, n, &crc, NULL), -EINVAL);
	zassert_equal(safe_data_init(NULL, buf, n, NULL, NULL), -EINVAL);
	zassert_equal(safe_data_init(NULL, buf, 0, &crc, NULL), -EINVAL);
	zassert_ok(safe_data_init(NULL, buf, n, &crc, NULL),
		   "NULL lock must be accepted");

	/* verify and verify_repair: payload required, len > 0. */
	zassert_equal(safe_data_verify(NULL, n, crc, NULL), -EINVAL);
	zassert_equal(safe_data_verify(buf, 0, crc, NULL), -EINVAL);
	zassert_equal(safe_data_verify_repair(NULL, n, crc, NULL), -EINVAL);
	zassert_equal(safe_data_verify_repair(buf, 0, crc, NULL), -EINVAL);

	/* read: payload, crc and out required, len > 0. */
	zassert_equal(safe_data_read(NULL, NULL, n, &crc, NULL, out), -EINVAL);
	zassert_equal(safe_data_read(NULL, buf, n, NULL, NULL, out), -EINVAL);
	zassert_equal(safe_data_read(NULL, buf, n, &crc, NULL, NULL), -EINVAL,
		      "read needs an out buffer");
	zassert_equal(safe_data_read(NULL, buf, 0, &crc, NULL, out), -EINVAL);

	/* write: payload, crc and in required, len > 0. */
	zassert_equal(safe_data_write(NULL, NULL, n, &crc, NULL, in), -EINVAL);
	zassert_equal(safe_data_write(NULL, buf, n, NULL, NULL, in), -EINVAL);
	zassert_equal(safe_data_write(NULL, buf, n, &crc, NULL, NULL), -EINVAL,
		      "write needs an input buffer");
	zassert_equal(safe_data_write(NULL, buf, 0, &crc, NULL, in), -EINVAL);

	/* update: payload, crc and mutator required, len > 0. */
	zassert_equal(safe_data_update(NULL, NULL, n, &crc, NULL, mut_noop,
				       NULL), -EINVAL);
	zassert_equal(safe_data_update(NULL, buf, n, NULL, NULL, mut_noop,
				       NULL), -EINVAL);
	zassert_equal(safe_data_update(NULL, buf, n, &crc, NULL, NULL, NULL),
		      -EINVAL, "update needs a mutator");
	zassert_equal(safe_data_update(NULL, buf, 0, &crc, NULL, mut_noop,
				       NULL), -EINVAL);

#if defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)
	/* commit: payload and crc required, len > 0. */
	zassert_equal(safe_data_commit(NULL, NULL, n, &crc, NULL), -EINVAL);
	zassert_equal(safe_data_commit(NULL, buf, n, NULL, NULL), -EINVAL);
	zassert_equal(safe_data_commit(NULL, buf, 0, &crc, NULL), -EINVAL);
#endif

	/* stats_get: out required (with or without CONFIG_SAFE_DATA_STATS). */
	zassert_equal(safe_data_stats_get(NULL), -EINVAL);

	/* A NULL lock selects the lock-free mode: valid calls succeed. */
	zassert_ok(safe_data_write(NULL, buf, n, &crc, NULL, in));
	zassert_ok(safe_data_read(NULL, buf, n, &crc, NULL, out));
	zassert_mem_equal(out, in, n);
	zassert_ok(safe_data_update(NULL, buf, n, &crc, NULL, mut_noop, NULL));
#if defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)
	zassert_ok(safe_data_commit(NULL, buf, n, &crc, NULL));
#endif
	zassert_ok(safe_data_verify(buf, n, crc, NULL));
}

#if !defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)
/* In this configuration, the header has no prototype. If the image links no
 * definition, a weak reference resolves to NULL. Thus the test can show that
 * the function is not part of the build. The test does not need a use that
 * fails to compile.
 */
extern int safe_data_commit(struct k_mutex *lock, void *payload, size_t len,
			    uint32_t *crc, void *shadow) __attribute__((weak));
#endif

/**
 * @brief Optional API surface matches the configuration
 *
 * SAFE_COMMIT and safe_data_commit() exist only with
 * CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT. SAFE_SECTION exists only with
 * CONFIG_SAFE_DATA_GNU_EXTENSIONS. If a Kconfig option is disabled, its macro
 * is not defined and the image links no safe_data_commit(). Thus a use fails
 * at build time. At the Strict level, both are absent.
 *
 * @testid{TC_SAFE_DATA_REDUCED_API_SURFACE}
 * @verifies SD-REQ-020
 * @active
 */
ZTEST(safe_data, test_reduced_api_surface)
{
	int (*volatile commit_fn)(struct k_mutex *, void *, size_t, uint32_t *,
				  void *) = safe_data_commit;
#if defined(SAFE_COMMIT)
	const bool commit_macro = true;
#else
	const bool commit_macro = false;
#endif
#if defined(SAFE_SECTION)
	const bool section_macro = true;
#else
	const bool section_macro = false;
#endif
	const bool commit_cfg = IS_ENABLED(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT);
	const bool section_cfg = IS_ENABLED(CONFIG_SAFE_DATA_GNU_EXTENSIONS);

	zassert_equal(commit_macro, commit_cfg,
		      "SAFE_COMMIT must exist exactly when it is configured");
	zassert_equal(commit_fn != NULL, commit_cfg,
		      "safe_data_commit() must be linked exactly when configured");
	zassert_equal(section_macro, section_cfg,
		      "SAFE_SECTION must exist exactly when it is configured");

	if (IS_ENABLED(CONFIG_SAFE_DATA_LEVEL_STRICT)) {
		zassert_false(commit_macro, "Strict: no SAFE_COMMIT");
		zassert_is_null(commit_fn, "Strict: no safe_data_commit()");
		zassert_false(section_macro, "Strict: no SAFE_SECTION");
	}
}

/* ----------------------------------------------------------------------- *
 * Concurrency: two threads share one container. The container lock must
 * serialize the read-modify-write of the producer against the reads of the
 * consumer. Thus the consumer never sees a torn (internally inconsistent)
 * snapshot. The producer writes the dependent fields one at a time on
 * purpose. It yields between the writes to make the race window wider.
 * ----------------------------------------------------------------------- */
struct cc_payload {
	uint32_t seq;
	uint32_t a;
	uint32_t b;
	uint32_t sum; /* invariant: sum == a + b */
};

SAFE_CONTAINER_DEFINE(safe_cc, struct cc_payload);
static struct safe_cc cc;

#define CC_ITERS 1000

static atomic_t cc_breaks;
static atomic_t cc_reads;

static int cc_advance(void *payload, void *user)
{
	struct cc_payload *s = payload;
	uint32_t n = ++s->seq;

	ARG_UNUSED(user);

	s->a = n;
	k_yield(); /* inconsistent for a short time, but the lock is held */
	s->b = n * 3U;
	k_yield();
	s->sum = s->a + s->b;
	return 0;
}

static K_THREAD_STACK_DEFINE(cc_prod_stack, 2048);
static K_THREAD_STACK_DEFINE(cc_cons_stack, 2048);
static struct k_thread cc_prod;
static struct k_thread cc_cons;

static void cc_producer(void *a, void *b, void *c)
{
	ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

	for (int i = 0; i < CC_ITERS; i++) {
		(void)SAFE_UPDATE(&cc, cc_advance, NULL);
		k_yield();
	}
}

static void cc_consumer(void *a, void *b, void *c)
{
	struct cc_payload snap;

	ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

	for (int i = 0; i < CC_ITERS; i++) {
		if (SAFE_READ(&cc, &snap) == 0) {
			if (snap.sum != snap.a + snap.b) {
				atomic_inc(&cc_breaks);
			}
			atomic_inc(&cc_reads);
		}
		k_yield();
	}
}

/**
 * @brief Concurrent access never gives a torn snapshot
 *
 * A producer changes dependent fields with SAFE_UPDATE. At the same time, a
 * consumer reads with SAFE_READ. Both threads run for many iterations. The
 * consumer never sees a snapshot that violates the payload invariant.
 *
 * @testid{TC_SAFE_DATA_CONCURRENT_ACCESS_IS_SERIALISED}
 * @verifies SD-REQ-016
 * @active
 */
ZTEST(safe_data, test_concurrent_access_is_serialised)
{
	struct cc_payload init = {0};

	zassert_ok(SAFE_INIT(&cc));
	zassert_ok(SAFE_WRITE(&cc, &init));
	atomic_clear(&cc_breaks);
	atomic_clear(&cc_reads);

	k_thread_create(&cc_prod, cc_prod_stack,
			K_THREAD_STACK_SIZEOF(cc_prod_stack), cc_producer,
			NULL, NULL, NULL, 5, 0, K_NO_WAIT);
	k_thread_create(&cc_cons, cc_cons_stack,
			K_THREAD_STACK_SIZEOF(cc_cons_stack), cc_consumer,
			NULL, NULL, NULL, 5, 0, K_NO_WAIT);

	zassert_ok(k_thread_join(&cc_prod, K_FOREVER));
	zassert_ok(k_thread_join(&cc_cons, K_FOREVER));

	zassert_true(atomic_get(&cc_reads) > 0, "consumer made no reads");
	zassert_equal(atomic_get(&cc_breaks), 0,
		      "lock failed to serialise: a torn snapshot was observed");
}

/* ----------------------------------------------------------------------- *
 * Diagnostics: self-test, statistics, fault-handler events, contract
 * enforcement, bounded locking.
 * ----------------------------------------------------------------------- */

/**
 * @brief Self-test reports a healthy mechanism
 *
 * On a healthy system, safe_data_selftest() passes. It runs a CRC known-answer
 * test and a seal/corrupt/detect(/recover) round trip on a scratch container.
 *
 * @testid{TC_SAFE_DATA_SELFTEST}
 * @verifies SD-REQ-017
 * @kconfig_depends{CONFIG_SAFE_DATA_SELFTEST}
 * @active
 */
ZTEST(safe_data, test_selftest)
{
#if defined(CONFIG_SAFE_DATA_SELFTEST)
	zassert_ok(safe_data_selftest(), "integrity mechanism must be healthy");
#else
	ztest_test_skip();
#endif
}

/**
 * @brief Statistics count every integrity event
 *
 * Each recovered-payload, recovered-tag, and unrecoverable detection
 * increments its own counter exactly once.
 *
 * @testid{TC_SAFE_DATA_STATS_COUNT_EVENTS}
 * @verifies SD-REQ-012
 * @kconfig_depends{CONFIG_SAFE_DATA_STATS}
 * @active
 */
ZTEST(safe_data, test_stats_count_events)
{
#if defined(CONFIG_SAFE_DATA_STATS)
	struct safe_data_stats st;
	struct payload out;

	safe_data_stats_reset();
	reset_to(1, 2, 3);

	if (IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		/* Corrupt the payload. The locked read repairs it from the
		 * shadow copy.
		 */
		sp.payload.a = 99;
		zassert_ok(SAFE_READ(&sp, &out));
		zassert_ok(safe_data_stats_get(&st));
		zassert_equal(st.recovered_payload, 1);

		/* Corrupt only the stored tag. The locked read reseals it to
		 * recover.
		 */
		sp._crc ^= 0xFFu;
		zassert_ok(SAFE_READ(&sp, &out));
		zassert_ok(safe_data_stats_get(&st));
		zassert_equal(st.recovered_tag, 1);
	}

	/* The statistics must also count unrecoverable corruption. */
#if CONFIG_SAFE_DATA_REDUNDANT
	sp.payload.a ^= 0x1111u;
	sp._shadow[0] ^= 0xAAu;
#else
	sp.payload.a ^= 0x1111u;
#endif
	zassert_equal(SAFE_VERIFY(&sp), -EILSEQ);
	zassert_ok(safe_data_stats_get(&st));
	zassert_equal(st.unrecoverable, 1);
#else
	struct safe_data_stats st;

	zassert_equal(safe_data_stats_get(&st), -ENOTSUP);
	ztest_test_skip();
#endif
}

static atomic_t cb_count;
static struct safe_data_fault_info cb_last;

static void fault_event_cb(const struct safe_data_fault_info *info)
{
	cb_last = *info;
	atomic_inc(&cb_count);
}

static void fault_event_cb_other(const struct safe_data_fault_info *info)
{
	ARG_UNUSED(info);
}

/**
 * @brief Registered handler receives all event kinds
 *
 * safe_data_fault_handler_register() accepts one callback. It rejects a second
 * registration with -EALREADY. A new registration of the same callback is
 * idempotent. The callback receives recovery events and unrecoverable faults
 * with a populated event descriptor.
 *
 * @testid{TC_SAFE_DATA_FAULT_HANDLER_EVENTS}
 * @verifies SD-REQ-013
 * @verifies SD-REQ-011
 * @active
 */
ZTEST(safe_data, test_fault_handler_events)
{
	atomic_clear(&cb_count);
	zassert_ok(safe_data_fault_handler_register(fault_event_cb));
	zassert_equal(safe_data_fault_handler_register(fault_event_cb_other),
		      -EALREADY, "second handler must be rejected");
	zassert_ok(safe_data_fault_handler_register(fault_event_cb),
		   "re-registering the same handler is idempotent");

	reset_to(4, 5, 6);

	if (IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		struct payload out;

		/* Recovery must be observable, not silent. */
		sp.payload.a = 0xBAD;
		zassert_ok(SAFE_READ(&sp, &out));
		zassert_true(atomic_get(&cb_count) >= 1);
		zassert_equal(cb_last.kind,
			      SAFE_DATA_FAULT_KIND_RECOVERED_PAYLOAD);
	}

	/* Unrecoverable corruption must reach the handler too. */
#if CONFIG_SAFE_DATA_REDUNDANT
	sp.payload.a ^= 0x2222u;
	sp._shadow[1] ^= 0x55u;
#else
	sp.payload.a ^= 0x2222u;
#endif
	zassert_equal(SAFE_VERIFY(&sp), -EILSEQ);
	zassert_equal(cb_last.kind, SAFE_DATA_FAULT_KIND_UNRECOVERABLE);
	zassert_equal(cb_last.len, sizeof(struct payload));

	zassert_ok(safe_data_fault_handler_register(NULL), "unregister");
}

static int mut_positive(void *payload, void *user)
{
	struct payload *p = payload;

	ARG_UNUSED(user);
	p->a = 0xDEAD;
	return 7; /* contract violation: positive return */
}

/**
 * @brief SAFE_UPDATE clamps and aborts a positive mutator return
 *
 * A positive return value from a mutator violates the contract. SAFE_UPDATE
 * then returns -EINVAL and aborts the transaction (rollback with the shadow
 * copy). The statistics count the violation.
 *
 * @testid{TC_SAFE_DATA_UPDATE_CLAMPS_POSITIVE_MUTATOR_RETURN}
 * @verifies SD-REQ-008
 * @active
 */
ZTEST(safe_data, test_update_clamps_positive_mutator_return)
{
	reset_to(10, 0, 0);
	zassert_equal(SAFE_UPDATE(&sp, mut_positive, NULL), -EINVAL,
		      "positive mutator return must be clamped to -EINVAL");

	if (IS_ENABLED(CONFIG_SAFE_DATA_REDUNDANT)) {
		struct payload out;

		zassert_ok(SAFE_READ(&sp, &out), "clamp must abort + roll back");
		zassert_equal(out.a, 10);
	} else {
		/* No rollback buffer: the partial write is detectable. */
		zassert_equal(SAFE_VERIFY(&sp), -EILSEQ);
	}

#if defined(CONFIG_SAFE_DATA_STATS)
	{
		struct safe_data_stats st;

		zassert_ok(safe_data_stats_get(&st));
		zassert_true(st.mutator_clamped >= 1);
	}
#endif
}

/**
 * @brief Write counts the corruption that it overwrites
 *
 * With CONFIG_SAFE_DATA_WRITE_CHECKS_OLD, a write over a corrupted payload
 * still succeeds. But first, the statistics count the evidence that the write
 * destroys.
 *
 * @testid{TC_SAFE_DATA_WRITE_OBSERVES_OVERWRITTEN_CORRUPTION}
 * @verifies SD-REQ-018
 * @kconfig_depends{CONFIG_SAFE_DATA_WRITE_CHECKS_OLD}
 * @kconfig_depends{CONFIG_SAFE_DATA_STATS}
 * @active
 */
ZTEST(safe_data, test_write_observes_overwritten_corruption)
{
#if defined(CONFIG_SAFE_DATA_WRITE_CHECKS_OLD) && defined(CONFIG_SAFE_DATA_STATS)
	struct payload v = { .a = 1, .b = 2, .c = 3 };
	struct safe_data_stats st;

	reset_to(100, 200, 30);
	safe_data_stats_reset();

	/* Corrupt the old payload, then overwrite it. The write must succeed,
	 * but the statistics must count the destroyed evidence.
	 */
	sp.payload.a = 0xBADF00D;
	zassert_ok(SAFE_WRITE(&sp, &v));
	zassert_ok(safe_data_stats_get(&st));
	zassert_equal(st.overwritten, 1,
		      "overwritten corruption must be observed");
	zassert_ok(SAFE_VERIFY(&sp));
#else
	ztest_test_skip();
#endif
}

#if CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS > 0 && defined(CONFIG_SAFE_DATA_LOCKING)
static int mut_hold(void *payload, void *user)
{
	ARG_UNUSED(payload);
	ARG_UNUSED(user);
	k_sleep(K_MSEC(10 * CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS));
	return 0;
}

static K_THREAD_STACK_DEFINE(holder_stack, 2048);
static struct k_thread holder_thread;

static void holder_fn(void *a, void *b, void *c)
{
	ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
	(void)SAFE_UPDATE(&sp, mut_hold, NULL);
}
#endif

/**
 * @brief Blocked access fails within the lock bound
 *
 * While another thread holds the container lock, every locked operation fails
 * with -ETIMEDOUT within CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS. The locked
 * operations are read, write, update, and also commit and SAFE_SECTION where
 * the configuration includes them. The statistics count each timeout. After
 * the holder releases the lock, the container is usable again.
 *
 * @testid{TC_SAFE_DATA_LOCK_TIMEOUT_IS_BOUNDED_AND_REPORTED}
 * @verifies SD-REQ-014
 * @kconfig_depends{CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS > 0}
 * @kconfig_depends{CONFIG_SAFE_DATA_LOCKING}
 * @active
 */
ZTEST(safe_data, test_lock_timeout_is_bounded_and_reported)
{
#if CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS > 0 && defined(CONFIG_SAFE_DATA_LOCKING)
	struct payload out;
	struct payload in = { .a = 2, .b = 2, .c = 2 };
	uint32_t delta = 1;
	uint32_t blocked = 0;
#if defined(CONFIG_SAFE_DATA_STATS)
	struct safe_data_stats before;
	struct safe_data_stats after;
#endif

	reset_to(1, 1, 1);
#if defined(CONFIG_SAFE_DATA_STATS)
	zassert_ok(safe_data_stats_get(&before));
#endif

	k_thread_create(&holder_thread, holder_stack,
			K_THREAD_STACK_SIZEOF(holder_stack), holder_fn,
			NULL, NULL, NULL, 5, 0, K_NO_WAIT);
	/* Let the holder take the container lock. The holder holds the lock
	 * for ten bounds. Each blocked operation below uses one bound.
	 */
	k_sleep(K_MSEC(CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS));

	zassert_equal(SAFE_READ(&sp, &out), -ETIMEDOUT,
		      "blocked read must fail within the configured bound");
	blocked++;
	zassert_equal(SAFE_WRITE(&sp, &in), -ETIMEDOUT,
		      "blocked write must fail within the configured bound");
	blocked++;
	zassert_equal(SAFE_UPDATE(&sp, mut_add, &delta), -ETIMEDOUT,
		      "blocked update must fail within the configured bound");
	blocked++;
#if defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)
	zassert_equal(SAFE_COMMIT(&sp), -ETIMEDOUT,
		      "blocked commit must fail within the configured bound");
	blocked++;
#endif
#if defined(CONFIG_SAFE_DATA_GNU_EXTENSIONS)
	{
		bool entered = false;

		SAFE_SECTION(&sp, p) {
			entered = true;
			p->a = 0;
		}
		zassert_false(entered,
			      "a blocked SAFE_SECTION must skip its block");
		blocked++;
	}
#endif

#if defined(CONFIG_SAFE_DATA_STATS)
	zassert_ok(safe_data_stats_get(&after));
	zassert_equal(after.lock_timeouts - before.lock_timeouts, blocked,
		      "each timeout must be observable");
#endif
	ARG_UNUSED(blocked);

	zassert_ok(k_thread_join(&holder_thread, K_FOREVER));
	zassert_ok(SAFE_READ(&sp, &out), "container must be usable again");
#else
	ztest_test_skip(); /* needs CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS > 0 */
#endif
}

/**
 * @defgroup safe_data_module Safe Data Test Application
 * @ingroup safe_data_tests
 * @brief Unit-test application for the Safe Data API (tests/safe_data).
 */

/**
 * @addtogroup safe_data
 * @ingroup safe_data_module
 */
ZTEST_SUITE(safe_data, NULL, NULL, NULL, NULL, NULL);
