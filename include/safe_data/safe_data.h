/*
 * Copyright (c) 2026 The safety-toolbox contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Safe Data API: generic containers with CRC protection and optional
 * redundancy.
 *
 * A "safe container" holds a user payload, a mutex, and an integrity tag (CRC).
 * It can also hold an optional shadow copy, which stores the inverted payload.
 * All access goes through a small set of functions and macros. These hold the
 * container lock for the full read-modify-write and seal or reseal the tag
 * automatically. Thus the design makes a stale tag or a torn update impossible.
 *
 * One type-erased core (safe_data.c) does the main work. The macros in this
 * file only derive (&payload, sizeof(payload), &crc, &lock, shadow) from a
 * typed container. Then they forward these values to the core.
 */

#ifndef SAFE_DATA_H_
#define SAFE_DATA_H_

#include <stdint.h>
#include <stddef.h>
#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <zephyr/toolchain.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * You can build the library standalone without the Kconfig fragment, for
 * example for host unit testing. This file gives safe defaults, so the header
 * is usable in both cases.
 */
#if !defined(CONFIG_SAFE_DATA_REDUNDANT)
#define CONFIG_SAFE_DATA_REDUNDANT 0
#endif

/* Locking is on by default. Standalone builds without the Kconfig fragment
 * also get one mutex for each container. If only one context accesses the
 * data, set CONFIG_SAFE_DATA_LOCKING=n to remove the mutex.
 */
#if !defined(CONFIG_SAFE_DATA_LOCKING) && !defined(CONFIG_SAFE_DATA)
#define CONFIG_SAFE_DATA_LOCKING 1
#endif

/* The other standalone defaults (without the Kconfig fragment) wait forever
 * for the lock and keep the full API surface.
 */
#if !defined(CONFIG_SAFE_DATA)
#if !defined(CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS)
#define CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS 0
#endif
#if !defined(CONFIG_SAFE_DATA_GNU_EXTENSIONS)
#define CONFIG_SAFE_DATA_GNU_EXTENSIONS 1
#endif
#if !defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)
#define CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT 1
#endif
#endif /* !CONFIG_SAFE_DATA */

/**
 * @defgroup safe_data_core_apis Type-Erased Core
 * @ingroup safe_data_apis
 * @brief Type-erased core operations. All integrity logic is in one audited place.
 *
 * For application code, the typed container layer
 * (@ref safe_data_container_apis) is the better choice. Its macros only derive
 * `(&payload, sizeof(payload), &crc, &lock, shadow)` from a typed container
 * and forward these values to the functions in this group.
 * @{
 */

/** @brief Return code for corruption that the shadow copy can recover.
 *
 * From safe_data_verify() (pure), this code means that the corruption is
 * *recoverable*. The payload was NOT modified. From safe_data_verify_repair(),
 * this code means that the function repaired the payload in place. The payload
 * is valid again after the tag is resealed.
 */
#define SAFE_DATA_RECOVERED (-EAGAIN)

/**
 * @brief Mutator callback for safe_data_update() and SAFE_UPDATE().
 *
 * The library calls the mutator while it holds the container lock, after it
 * verified the payload. Change @p payload in place. To commit, return 0. The
 * library then reseals the integrity tag. To abort, return a negative errno.
 * The library then rolls back the payload or keeps it as it is, and does NOT
 * reseal it.
 *
 * A positive return value is a contract violation. The library clamps it to
 * -EINVAL, aborts the transaction, and counts the event in the statistics.
 *
 * @param payload Pointer to the (verified) payload. Cast it to its real type.
 * @param user    Opaque user context, forwarded from the call site.
 * @return 0 to commit, or a negative errno to abort the transaction.
 */
typedef int (*safe_data_mutator_t)(void *payload, void *user);

/** @} */ /* safe_data_core_apis */

/**
 * @defgroup safe_data_diag_apis Diagnostics and Fault Handling
 * @ingroup safe_data_apis
 * @brief Integrity-event reporting: fault handler, statistics, self-test.
 *
 * A health monitor connects to this observability interface. The library
 * reports each integrity event exactly once for each detection. The integrity
 * events are recovery, unrecoverable corruption, lock timeout, overwritten
 * payload contents, and clamped mutator return.
 * @{
 */

/** @brief Kind of integrity event for the fault handler and the statistics. */
enum safe_data_fault_kind {
	/** Corruption detected. No shadow copy can prove that the data is correct. */
	SAFE_DATA_FAULT_KIND_UNRECOVERABLE,
	/** Stored tag was stale or corrupted. Payload and shadow copy agree. Resealed. */
	SAFE_DATA_FAULT_KIND_RECOVERED_TAG,
	/** Payload was corrupted. Restored from the shadow copy. */
	SAFE_DATA_FAULT_KIND_RECOVERED_PAYLOAD,
	/** It was not possible to take a container lock in the configured time limit. */
	SAFE_DATA_FAULT_KIND_LOCK_TIMEOUT,
	/** Verification before a write found a corrupted old payload (observe only). */
	SAFE_DATA_FAULT_KIND_OVERWRITTEN,
	/** A mutator returned a positive value (contract violation, clamped). */
	SAFE_DATA_FAULT_KIND_MUTATOR_CLAMPED,
};

/** @brief Event descriptor passed to the registered fault handler. */
struct safe_data_fault_info {
	/** Kind of the reported integrity event. */
	enum safe_data_fault_kind kind;
	/** Affected payload, or NULL if not applicable (for example, lock timeout). */
	const void *payload;
	/** Payload size in bytes, or 0 if not applicable. */
	size_t len;
};

/**
 * @brief Callback for fault and diagnostic events.
 *
 * The library can call this handler while it holds the lock of the affected
 * container. Thus the handler must not block and must not access any safe
 * container. AoU: record the event, set a flag or a semaphore for a monitor
 * thread, or drive the safe state.
 *
 * @param info Event descriptor (kind, affected payload, size). It is valid only
 *             during the call. Copy the data that you need.
 */
typedef void (*safe_data_fault_cb_t)(const struct safe_data_fault_info *info);

/**
 * @brief Register the fault handler callback.
 *
 * A registered callback receives ALL integrity events, for example recoveries,
 * timeouts, overwritten corrupted payloads, and clamped returns. This does not
 * depend on the configured CONFIG_SAFE_DATA_FAULT_* reaction. That reaction
 * still controls the control-flow response to an unrecoverable fault (return
 * or panic).
 *
 * @param cb Handler, or NULL to unregister.
 * @return 0 on success, -EALREADY if a (different) handler is registered.
 *
 * @satisfies SD-REQ-013
 */
int safe_data_fault_handler_register(safe_data_fault_cb_t cb);

/**
 * @brief Legacy fault handler that the user can override (weak).
 *
 * The library calls this handler for *unrecoverable* faults if
 * CONFIG_SAFE_DATA_FAULT_HANDLER is selected and no callback is registered with
 * safe_data_fault_handler_register(). A registered callback has priority. The
 * default implementation writes a log message and returns. The execution-context
 * constraints of safe_data_fault_cb_t also apply to this handler.
 *
 * @param payload Pointer to the payload that failed verification.
 * @param len     Payload size in bytes.
 *
 * @satisfies SD-REQ-011
 */
void safe_data_fault_handler(const void *payload, size_t len);

/** @brief Global fault/recovery statistics (CONFIG_SAFE_DATA_STATS). */
struct safe_data_stats {
	/** Stale or corrupted stored tag, repaired by a reseal (data was intact). */
	uint32_t recovered_tag;
	/** Corrupted payload, restored from the shadow copy. */
	uint32_t recovered_payload;
	/** Unrecoverable corruption detections. */
	uint32_t unrecoverable;
	/** Attempts to take the lock that reached CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS. */
	uint32_t lock_timeouts;
	/** Corrupted old payload contents, found (and replaced) by a write. */
	uint32_t overwritten;
	/** Positive mutator return values clamped to -EINVAL. */
	uint32_t mutator_clamped;
};

/**
 * @brief Get a snapshot of the global statistics.
 *
 * @param out Destination for the counter snapshot.
 * @return 0 on success, -EINVAL on NULL, -ENOTSUP without CONFIG_SAFE_DATA_STATS.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-012
 */
int safe_data_stats_get(struct safe_data_stats *out);

/** @brief Reset all statistics counters to zero. */
void safe_data_stats_reset(void);

#if defined(CONFIG_SAFE_DATA_SELFTEST) || defined(__DOXYGEN__)
/**
 * @brief Self-test of the integrity mechanism itself.
 *
 * This function runs a known-answer test of the configured CRC backend. It also
 * runs a seal/corrupt/detect(/recover) round trip on a scratch container. It
 * does not trigger the configured fault reaction and does not change the
 * statistics.
 *
 * @return 0 if the mechanism is healthy, -EFAULT if any step fails.
 *
 * @satisfies SD-REQ-017
 * @kconfig_depends{defined(CONFIG_SAFE_DATA_SELFTEST)}
 */
int safe_data_selftest(void);

/**
 * @brief Result of the boot-time self-test (CONFIG_SAFE_DATA_SELFTEST_BOOT).
 * @return 0 if healthy, -EFAULT if failed, -EAGAIN if not run (yet).
 *
 * @kconfig_depends{defined(CONFIG_SAFE_DATA_SELFTEST)}
 */
int safe_data_selftest_result(void);
#endif /* CONFIG_SAFE_DATA_SELFTEST */

/** @} */ /* safe_data_diag_apis */

/* ------------------------------------------------------------------------- *
 * Type-erased core API. For application code, the typed macros later in this
 * file are the better choice.
 * All functions return 0 on success or a negative errno. A NULL pointer for a
 * required argument gives -EINVAL. The @p lock argument is optional. To skip
 * locking, pass NULL. The typed macros do this if CONFIG_SAFE_DATA_LOCKING=n.
 * ------------------------------------------------------------------------- */

/**
 * @addtogroup safe_data_core_apis
 * @{
 */

/**
 * @brief Initialize the lock and seal the current payload contents.
 *
 * Call this function once before any other operation. Before the seal, the
 * payload must be fully written (no indeterminate padding).
 *
 * @param lock    Container mutex (initialized here).
 * @param payload Payload buffer.
 * @param len     Payload size in bytes (> 0).
 * @param crc     Integrity tag storage.
 * @param shadow  Shadow copy buffer of @p len bytes, or NULL if disabled.
 * @return 0 on success, -EINVAL on invalid arguments.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-001
 */
int safe_data_init(struct k_mutex *lock, void *payload, size_t len,
		   uint32_t *crc, void *shadow);

/**
 * @brief Verify payload integrity. Pure: read-only and lock-free. It NEVER
 *        modifies the payload, so a call at the same time as writers is safe.
 *        In that case, the function can report a transient mismatch. A caller
 *        that needs atomicity must use the higher-level helpers.
 *
 * @param payload Payload buffer to verify.
 * @param len     Payload size in bytes (> 0).
 * @param crc     Stored integrity tag to compare with.
 * @param shadow  Shadow copy buffer of @p len bytes, or NULL if disabled.
 * @return 0 if valid, SAFE_DATA_RECOVERED (-EAGAIN) if corrupted but
 *         recoverable from the shadow copy (payload not changed), -EILSEQ if
 *         corrupted and unrecoverable, -EINVAL on invalid arguments.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-003
 * @satisfies SD-REQ-011
 */
int safe_data_verify(const void *payload, size_t len, uint32_t crc,
		     const void *shadow);

/**
 * @brief Verify payload integrity and repair recoverable corruption in place.
 *
 * The caller MUST hold the container lock (or equivalent external mutual
 * exclusion) during this call. The repair writes to the payload. If a repair
 * and a write occur at the same time, they can corrupt live data. The locked
 * helpers (read, update, SAFE_SECTION) call this function internally. After
 * SAFE_DATA_RECOVERED, the caller reseals the stored tag to make the repair
 * durable.
 *
 * @param payload Payload buffer to verify and, if recoverable, repair in place.
 * @param len     Payload size in bytes (> 0).
 * @param crc     Stored integrity tag to compare with.
 * @param shadow  Shadow copy buffer of @p len bytes, or NULL if disabled.
 * @return 0 if valid, SAFE_DATA_RECOVERED (-EAGAIN) if the payload was repaired
 *         from the shadow copy (reseal necessary), -EILSEQ if corrupted and
 *         unrecoverable, -EINVAL on invalid arguments.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-004
 * @satisfies SD-REQ-009
 * @satisfies SD-REQ-010
 * @satisfies SD-REQ-011
 */
int safe_data_verify_repair(void *payload, size_t len, uint32_t crc,
			    void *shadow);

/**
 * @brief Verify the payload under the container lock and copy it to @p out.
 *
 * Before the copy, the function repairs and reseals recoverable corruption.
 * Thus a return value of 0 always means that @p out holds a valid snapshot.
 *
 * @param lock    Container mutex, or NULL to skip locking.
 * @param payload Payload buffer.
 * @param len     Payload size in bytes (> 0).
 * @param crc     Integrity tag storage (resealed after a repair).
 * @param shadow  Shadow copy buffer of @p len bytes, or NULL if disabled.
 * @param out     Destination buffer of @p len bytes for the verified copy.
 * @return 0 on success (also after a recovery), -EILSEQ if unrecoverable,
 *         -EINVAL on invalid arguments, -ETIMEDOUT if the lock time limit
 *         expired.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-005
 * @satisfies SD-REQ-014
 * @satisfies SD-REQ-015
 * @satisfies SD-REQ-016
 */
int safe_data_read(struct k_mutex *lock, void *payload, size_t len,
		   uint32_t *crc, void *shadow, void *out);

/**
 * @brief Copy @p in into the payload under the container lock and reseal the
 *        integrity tag.
 *
 * With CONFIG_SAFE_DATA_WRITE_CHECKS_OLD, the function first verifies the old
 * payload contents. It reports detected corruption (statistics and fault
 * callback, kind OVERWRITTEN). This report does not change the result of the
 * write.
 *
 * @param lock    Container mutex, or NULL to skip locking.
 * @param payload Payload buffer (overwritten).
 * @param len     Payload size in bytes (> 0).
 * @param crc     Integrity tag storage (resealed).
 * @param shadow  Shadow copy buffer of @p len bytes, or NULL if disabled.
 * @param in      Source buffer of @p len bytes to copy into the payload.
 * @return 0 on success, -EINVAL on invalid arguments, -ETIMEDOUT if the lock
 *         time limit expired.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-006
 * @satisfies SD-REQ-018
 * @satisfies SD-REQ-014
 * @satisfies SD-REQ-015
 * @satisfies SD-REQ-016
 */
int safe_data_write(struct k_mutex *lock, void *payload, size_t len,
		    uint32_t *crc, void *shadow, const void *in);

/**
 * @brief Atomic read-modify-write: lock, verify, run @p fn, reseal on success.
 *
 * This is the correct "checkout". The function holds the lock for the full
 * transaction and reseals the integrity tag automatically. Thus the tag can
 * never become stale.
 *
 * @param lock    Container mutex, or NULL to skip locking.
 * @param payload Payload buffer, verified before and resealed after @p fn.
 * @param len     Payload size in bytes (> 0).
 * @param crc     Integrity tag storage (resealed on commit).
 * @param shadow  Shadow copy buffer of @p len bytes, or NULL if disabled.
 *                Without the shadow copy, there is no rollback buffer. Then a
 *                mutator that aborts must not modify the payload.
 * @param fn      Mutator. The function calls it with the lock held, after it
 *                verified the payload.
 * @param user    Opaque context, forwarded to @p fn.
 * @return 0 on success. The negative return value of the mutator if it aborts
 *         (the function clamps a positive mutator return value to -EINVAL).
 *         -EILSEQ if the verification before the mutator finds unrecoverable
 *         corruption. -EINVAL on invalid arguments. -ETIMEDOUT if the lock
 *         time limit expired.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-007
 * @satisfies SD-REQ-008
 * @satisfies SD-REQ-014
 * @satisfies SD-REQ-015
 * @satisfies SD-REQ-016
 */
int safe_data_update(struct k_mutex *lock, void *payload, size_t len,
		     uint32_t *crc, void *shadow,
		     safe_data_mutator_t fn, void *user);

#if defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT) || defined(__DOXYGEN__)
/**
 * @brief Reseal after an explicit external modification (advanced use).
 *        Lock, recompute the integrity tag, unlock.
 *
 * @warning This function reseals the current memory contents with NO
 *          verification. Thus it can seal corrupted data. It is available
 *          only with CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT (off at the
 *          Strict level).
 *
 * @param lock    Container mutex, or NULL to skip locking.
 * @param payload Payload buffer. The function seals its current contents as
 *                they are.
 * @param len     Payload size in bytes (> 0).
 * @param crc     Integrity tag storage (recomputed).
 * @param shadow  Shadow copy buffer of @p len bytes (refreshed), or NULL if
 *                disabled.
 * @return 0 on success, -EINVAL on invalid arguments, -ETIMEDOUT if the lock
 *         time limit expired.
 *
 * @satisfies SD-REQ-002
 * @satisfies SD-REQ-022
 * @satisfies SD-REQ-014
 * @satisfies SD-REQ-015
 * @satisfies SD-REQ-016
 * @satisfies SD-REQ-020
 * @kconfig_depends{defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)}
 */
int safe_data_commit(struct k_mutex *lock, void *payload, size_t len,
		     uint32_t *crc, void *shadow);
#endif /* CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT */

/** @} */ /* safe_data_core_apis */

/* Implementation details that the SAFE_SECTION macro also uses. */
void z_safe_data_seal(void *payload, size_t len, uint32_t *crc, void *shadow);
void z_safe_data_lock_failed(void);

/* Time limit to take the lock. The value 0 keeps the legacy behavior (wait forever). */
#if CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS > 0
#define Z_SAFE_LOCK_TIMEOUT K_MSEC(CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS)
#else
#define Z_SAFE_LOCK_TIMEOUT K_FOREVER
#endif

/* Lock helpers that accept NULL. A NULL lock (locking disabled) is a no-op.
 * The core and SAFE_SECTION use these helpers, so the same code works with or
 * without a mutex.
 *
 * z_safe_lock() returns 0 if the lock is held (or not necessary). It returns
 * -ETIMEDOUT if the configured time limit to take the lock expired. A call
 * from an ISR is never legal.
 */
static inline int z_safe_lock(struct k_mutex *lock)
{
	if (lock != NULL) {
		__ASSERT(!k_is_in_isr(),
			 "safe_data: locking API is not ISR-safe");
		if (k_mutex_lock(lock, Z_SAFE_LOCK_TIMEOUT) != 0) {
			/* Do not return -EAGAIN (kernel timeout), because
			 * SAFE_DATA_RECOVERED has the same value.
			 */
			return -ETIMEDOUT;
		}
	}
	return 0;
}

static inline void z_safe_unlock(struct k_mutex *lock)
{
	if (lock != NULL) {
		k_mutex_unlock(lock);
	}
}

/* ------------------------------------------------------------------------- *
 * Typed convenience layer.
 * ------------------------------------------------------------------------- */

/**
 * @defgroup safe_data_container_apis Containers and Typed Access
 * @ingroup safe_data_apis
 * @brief Typed container definition and access macros (the primary API).
 *
 * Declare a container type with SAFE_CONTAINER_DEFINE(). Then access the
 * container only through the SAFE_* operations. These operations derive the
 * type-erased arguments at compile time and forward them to
 * @ref safe_data_core_apis.
 * @{
 */

/* The detection strength of a CRC decreases sharply when the payload becomes
 * too large for it. These limits keep the configured tag in its useful
 * Hamming-distance range. Use SAFE_CONTAINER_DEFINE_UNCHECKED only with a
 * documented deviation.
 */
#if defined(CONFIG_SAFE_DATA_CRC8_CCITT)
#define Z_SAFE_DATA_MAX_PAYLOAD 16
#elif defined(CONFIG_SAFE_DATA_CRC16_CCITT)
#define Z_SAFE_DATA_MAX_PAYLOAD 256
#else /* CRC32 */
#define Z_SAFE_DATA_MAX_PAYLOAD SIZE_MAX
#endif

#define Z_SAFE_CONTAINER_BODY(_payload_type)                                   \
		IF_ENABLED(CONFIG_SAFE_DATA_LOCKING, (struct k_mutex _lock;))   \
		uint32_t _crc;                                                 \
		IF_ENABLED(CONFIG_SAFE_DATA_REDUNDANT,                         \
			   (uint8_t _shadow[sizeof(_payload_type)];))          \
		_payload_type payload;

/**
 * @brief Declare a CRC-protected container type that holds @p _payload_type.
 *
 * The macro generates a struct with an optional mutex, an integrity tag, an
 * optional shadow copy, and the user payload. The mutex is present only with
 * CONFIG_SAFE_DATA_LOCKING (the default). The shadow copy is present only with
 * CONFIG_SAFE_DATA_REDUNDANT.
 *
 * At compile time, the macro rejects zero-size payloads. It also rejects
 * payloads that are larger than the size limit of the configured tag (CRC-8:
 * 16 bytes, CRC-16: 256 bytes).
 *
 * Usage:
 * @code
 *   SAFE_CONTAINER_DEFINE(safe_config, struct system_config);
 *   static struct safe_config cfg;
 * @endcode
 *
 * @param _container_name Name of the generated struct type.
 * @param _payload_type   Complete type of the protected payload.
 *
 * @satisfies SD-REQ-019
 */
#define SAFE_CONTAINER_DEFINE(_container_name, _payload_type)                  \
	struct _container_name {                                               \
		BUILD_ASSERT(sizeof(_payload_type) > 0,                        \
			     "safe_data: zero-size payload");                  \
		BUILD_ASSERT(sizeof(_payload_type) <= Z_SAFE_DATA_MAX_PAYLOAD, \
			     "safe_data: payload too large for the configured" \
			     " integrity tag (see Z_SAFE_DATA_MAX_PAYLOAD)");  \
		Z_SAFE_CONTAINER_BODY(_payload_type)                           \
	}

/**
 * @brief Same as SAFE_CONTAINER_DEFINE, but without the size limit for tag
 *        strength. For documented deviations only.
 *
 * @param _container_name Name of the generated struct type.
 * @param _payload_type   Complete type of the protected payload.
 */
#define SAFE_CONTAINER_DEFINE_UNCHECKED(_container_name, _payload_type)        \
	struct _container_name {                                               \
		BUILD_ASSERT(sizeof(_payload_type) > 0,                        \
			     "safe_data: zero-size payload");                  \
		Z_SAFE_CONTAINER_BODY(_payload_type)                           \
	}

/* Resolves the shadow copy pointer to &_shadow[0] or NULL at compile time. */
#define _SAFE_SHADOW(_c)                                                       \
	COND_CODE_1(CONFIG_SAFE_DATA_REDUNDANT, ((_c)->_shadow), (NULL))

/* Resolves the lock pointer to &_lock or NULL at compile time. If locking is
 * disabled, the core functions receive NULL and skip serialization.
 */
#define _SAFE_LOCK(_c)                                                         \
	COND_CODE_1(CONFIG_SAFE_DATA_LOCKING, (&(_c)->_lock), (NULL))

/**
 * @brief Initialize and seal a container. @see safe_data_init
 * @param _c Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @return As safe_data_init().
 */
#define SAFE_INIT(_c)                                                          \
	safe_data_init(_SAFE_LOCK(_c), &(_c)->payload, sizeof((_c)->payload),  \
		       &(_c)->_crc, _SAFE_SHADOW(_c))

/**
 * @brief Verify integrity only (pure, never modifies the payload).
 * @see safe_data_verify
 * @param _c Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @return As safe_data_verify().
 */
#define SAFE_VERIFY(_c)                                                        \
	safe_data_verify(&(_c)->payload, sizeof((_c)->payload), (_c)->_crc,    \
			 _SAFE_SHADOW(_c))

/**
 * @brief Verified copy out to @p _out_ptr. @see safe_data_read
 * @param _c      Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @param _out_ptr Destination buffer of at least sizeof(payload) bytes.
 * @return As safe_data_read().
 */
#define SAFE_READ(_c, _out_ptr)                                                \
	safe_data_read(_SAFE_LOCK(_c), &(_c)->payload, sizeof((_c)->payload),  \
		       &(_c)->_crc, _SAFE_SHADOW(_c), (_out_ptr))

/**
 * @brief Verified copy in from @p _in_ptr, then reseal. @see safe_data_write
 * @param _c     Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @param _in_ptr Source buffer of at least sizeof(payload) bytes.
 * @return As safe_data_write().
 */
#define SAFE_WRITE(_c, _in_ptr)                                                \
	safe_data_write(_SAFE_LOCK(_c), &(_c)->payload, sizeof((_c)->payload), \
			&(_c)->_crc, _SAFE_SHADOW(_c), (_in_ptr))

/**
 * @brief Atomic read-modify-write with a callback. @see safe_data_update
 * @param _c    Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @param _fn   Mutator of type safe_data_mutator_t.
 * @param _user Opaque context forwarded to @p _fn.
 * @return As safe_data_update().
 */
#define SAFE_UPDATE(_c, _fn, _user)                                            \
	safe_data_update(_SAFE_LOCK(_c), &(_c)->payload, sizeof((_c)->payload),\
			 &(_c)->_crc, _SAFE_SHADOW(_c), (_fn), (_user))

#if defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT) || defined(__DOXYGEN__)
/**
 * @brief Reseal after an explicit external modification. @see safe_data_commit
 * @param _c Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @return As safe_data_commit().
 *
 * @satisfies SD-REQ-020
 * @kconfig_depends{defined(CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT)}
 */
#define SAFE_COMMIT(_c)                                                        \
	safe_data_commit(_SAFE_LOCK(_c), &(_c)->payload,                       \
			 sizeof((_c)->payload), &(_c)->_crc, _SAFE_SHADOW(_c))
#endif /* CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT */

/**
 * @brief Scoped lock and verify ... reseal and unlock around a block.
 *
 * In the block, @p _pvar is a typed pointer to the (verified) payload. You can
 * use it with plain C syntax. On normal exit, the macro reseals the integrity
 * tag and releases the lock. This macro is the ergonomic, leak-free
 * replacement for the original "checkout pointer / remember to update" pattern.
 *
 * The block runs only if the verification before the block passes (or if the
 * payload was recovered from the shadow copy). On an unrecoverable fault, the
 * macro skips the block and releases the lock. The configured fault action
 * already ran in safe_data_verify().
 *
 * @code
 *   SAFE_SECTION(&cfg, p) {
 *       p->temperature = 90;
 *       p->fan_enabled = (p->temperature > 85);
 *   }
 * @endcode
 *
 * @note Do not use `return` or `goto` to leave the block. These skip the
 *       reseal and the unlock. You can use `break` or `continue`. Both exit
 *       the block normally, and the macro then reseals and unlocks.
 *
 * @note This macro uses GNU C extensions (statement expressions, __typeof__)
 *       and hides control flow in a macro. It is available only with
 *       CONFIG_SAFE_DATA_GNU_EXTENSIONS (off at the Strict level). SAFE_UPDATE
 *       gives the same atomicity guarantee in standard C.
 *
 * If the macro cannot take the container lock within
 * CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS, it also skips the block and reports the
 * lock-timeout event.
 *
 * @param _c    Pointer to a container declared with SAFE_CONTAINER_DEFINE().
 * @param _pvar Name of the typed payload-pointer variable. Its scope is the
 *              block.
 *
 * @satisfies SD-REQ-021
 * @satisfies SD-REQ-014
 * @satisfies SD-REQ-015
 * @satisfies SD-REQ-016
 * @satisfies SD-REQ-020
 * @kconfig_depends{defined(CONFIG_SAFE_DATA_GNU_EXTENSIONS)}
 */
#if defined(CONFIG_SAFE_DATA_GNU_EXTENSIONS) || defined(__DOXYGEN__)
/* SAFE_SECTION state after the block ran. The loop step already resealed the
 * tag and released the lock. The value is positive, so it cannot be equal to a
 * return value of safe_data_verify_repair() or to -ETIMEDOUT.
 */
#define Z_SAFE_SECTION_DONE 1

#define SAFE_SECTION(_c, _pvar)                                                \
	for (int _sd_st = ((z_safe_lock(_SAFE_LOCK(_c)) == 0)                  \
			   ? safe_data_verify_repair(&(_c)->payload,           \
					    sizeof((_c)->payload), (_c)->_crc, \
					    _SAFE_SHADOW(_c))                  \
			   : (z_safe_data_lock_failed(), -ETIMEDOUT));         \
	     /* The block runs on valid (0) or recovered (-EAGAIN). The        \
	      * condition releases the lock only after a failed verification.  \
	      * After a lock timeout, the lock is not held. After the block,   \
	      * the loop step already released the lock.                       \
	      */                                                               \
	     ({ bool _ok = (_sd_st == 0 || _sd_st == SAFE_DATA_RECOVERED);     \
		if (!_ok && _sd_st != -ETIMEDOUT &&                            \
		    _sd_st != Z_SAFE_SECTION_DONE) {                           \
			z_safe_unlock(_SAFE_LOCK(_c));                         \
		}                                                              \
		_ok; });                                                       \
	     z_safe_data_seal(&(_c)->payload, sizeof((_c)->payload),           \
			      &(_c)->_crc, _SAFE_SHADOW(_c)),                  \
	     z_safe_unlock(_SAFE_LOCK(_c)), _sd_st = Z_SAFE_SECTION_DONE)      \
		for (__typeof__((_c)->payload) *_pvar = &(_c)->payload;        \
		     _pvar != NULL; _pvar = NULL)
#endif /* CONFIG_SAFE_DATA_GNU_EXTENSIONS */

/** @} */ /* safe_data_container_apis */

#ifdef __cplusplus
}
#endif

#endif /* SAFE_DATA_H_ */
