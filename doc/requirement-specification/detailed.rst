Detailed Requirements
#####################

Each detailed requirement refines exactly one :doc:`top-level requirement
<top-level>`. Test cases of the *Test Specification* verify the detailed
requirements through their ``verifies`` links.

.. contents::
   :local:
   :depth: 1

Integrity detection (SD-TOP-001)
================================

.. requirement:: Sealing on initialization
   :id: SD-REQ-001
   :status: approved
   :tags: core
   :refines: SD-TOP-001

   ``safe_data_init()`` shall:

   - if locking is configured, initialize the container lock.
   - seal the current payload contents, that is:

     - compute the integrity tag over the full payload.
     - if ``CONFIG_SAFE_DATA_REDUNDANT`` is enabled, refresh the inverted
       shadow copy.

.. requirement:: Pure verification
   :id: SD-REQ-003
   :status: approved
   :tags: core
   :refines: SD-TOP-001

   ``safe_data_verify()`` shall have no side effects on the protected data.
   It shall never modify the payload, the stored tag, or the shadow copy. It
   shall return:

   - ``0`` for an intact payload.
   - ``SAFE_DATA_RECOVERED`` for a corruption that the shadow copy can repair.
   - ``-EILSEQ`` for an unrecoverable corruption.

.. requirement:: Verified read
   :id: SD-REQ-005
   :status: approved
   :tags: operations
   :refines: SD-TOP-001

   ``safe_data_read()`` shall do these steps in this order, under the
   container lock:

   #. Verify the payload.
   #. If the corruption is recoverable, repair the payload from the shadow
      copy. Reseal to make the repair durable.
   #. Only then, copy the payload to the buffer of the caller.

   If the corruption is unrecoverable, the read shall fail with ``-EILSEQ``
   and no data shall be copied.

Consistent modification (SD-TOP-002)
====================================

.. requirement:: Atomic sealed write
   :id: SD-REQ-006
   :status: approved
   :tags: operations
   :refines: SD-TOP-002

   ``safe_data_write()`` shall replace the payload and reseal the integrity
   tag (and the shadow copy) as one operation under the container lock. This
   makes a stale tag after a write impossible by construction.

.. requirement:: Transactional read-modify-write
   :id: SD-REQ-007
   :status: approved
   :tags: operations
   :refines: SD-TOP-002

   ``safe_data_update()`` shall hold the container lock across the full
   verify → mutate → reseal sequence. The return value of the mutator sets
   the result:

   - If the mutator returns ``0``, the update commits (the tag is resealed).
   - If the mutator returns a negative errno, the update aborts. With the
     shadow copy, the payload shall be rolled back to the value before the
     update. The error code of the mutator shall be returned unchanged.

.. requirement:: Serialized access — no torn snapshots
   :id: SD-REQ-016
   :status: approved
   :tags: concurrency
   :refines: SD-TOP-002

   If locking is enabled, concurrent readers and writers of one container
   shall be serialized. The serialization shall make sure that a reader can
   never observe a torn (internally inconsistent) payload snapshot.

.. requirement:: Scoped access block
   :id: SD-REQ-021
   :status: approved
   :tags: operations, kconfig-SAFE_DATA_GNU_EXTENSIONS
   :refines: SD-TOP-002

   ``SAFE_SECTION`` shall:

   - take the container lock before the block runs.
   - verify the payload before the block runs. If the corruption is
     recoverable, it shall also repair the payload before the block runs.
   - make a typed payload pointer available inside the block.
   - reseal and release the lock on normal exit from the scope.

   If the verification fails or the lock times out, the block shall be
   skipped.

.. requirement:: Unchecked commit
   :id: SD-REQ-022
   :status: approved
   :tags: operations, kconfig-SAFE_DATA_ALLOW_UNCHECKED_COMMIT
   :refines: SD-TOP-002

   If ``safe_data_commit()`` is available, it shall recompute the integrity
   tag (and refresh the shadow copy) over the current payload contents. It
   shall do this under the container lock, without a verification before the
   recompute. This function is the audited escape hatch for external
   low-level modifications.

Single-fault recovery (SD-TOP-003)
==================================

.. requirement:: In-place repair under mutual exclusion
   :id: SD-REQ-004
   :status: approved
   :tags: core, recovery
   :refines: SD-TOP-003

   ``safe_data_verify_repair()`` shall restore a recoverable payload in place
   from the shadow copy, and report ``SAFE_DATA_RECOVERED``. The caller must
   hold the container lock (or provide equivalent external mutual exclusion).
   The locked operations (read, update, ``SAFE_SECTION``) use this function
   internally.

.. requirement:: Single-copy fault recovery
   :id: SD-REQ-009
   :status: approved
   :tags: recovery
   :links: SD-REQ-004
   :refines: SD-TOP-003

   If ``CONFIG_SAFE_DATA_REDUNDANT`` is enabled, the locked operations shall
   recover from each of the two single-copy fault classes:

   (a) Corrupted payload with an intact shadow copy: the operation shall
       restore the payload.
   (b) Corrupted stored tag, with the payload and the shadow copy consistent:
       the operation shall reseal the tag.

   The recovered value shall be equal to the last committed value.

.. requirement:: Double-fault detection
   :id: SD-REQ-010
   :status: approved
   :tags: recovery
   :refines: SD-TOP-003

   If the payload and the shadow copy are inconsistent, and neither matches
   the stored tag, no copy is a reliable source for the data. In this case,
   the verification shall report ``-EILSEQ`` (unrecoverable) and shall not
   fabricate a repair.

Fault reaction and observability (SD-TOP-004)
=============================================

.. requirement:: Configurable unrecoverable-fault reaction
   :id: SD-REQ-011
   :status: approved
   :tags: fault-handling
   :refines: SD-TOP-004

   The control-flow reaction to an unrecoverable fault shall be selectable at
   build time, from these reactions:

   - return the error code (``CONFIG_SAFE_DATA_FAULT_RETURN``).
   - call the fault handler (``CONFIG_SAFE_DATA_FAULT_HANDLER``).
   - panic (``CONFIG_SAFE_DATA_FAULT_PANIC``).

.. requirement:: Integrity-event statistics
   :id: SD-REQ-012
   :status: approved
   :tags: diagnostics, kconfig-SAFE_DATA_STATS
   :refines: SD-TOP-004

   If ``CONFIG_SAFE_DATA_STATS`` is enabled, every integrity event shall be
   counted exactly once per detection. The counts shall be in a global
   statistics block that can be read with ``safe_data_stats_get()``. The
   integrity events are:

   - recovered-from-tag
   - recovered-from-shadow
   - unrecoverable
   - lock timeout
   - overwritten-corrupt
   - clamped mutator return

.. requirement:: Fault-handler registration and event reporting
   :id: SD-REQ-013
   :status: approved
   :tags: diagnostics
   :refines: SD-TOP-004

   ``safe_data_fault_handler_register()`` shall accept exactly one callback:

   - A second registration of a different callback shall be rejected with
     ``-EALREADY``.
   - A new registration of the same callback shall succeed.
   - An unregistration with ``NULL`` shall succeed.

   A registered callback shall receive **all** integrity event kinds with a
   populated event descriptor. The configured unrecoverable-fault reaction
   shall not change this.

.. requirement:: Write shall not silently mask corruption
   :id: SD-REQ-018
   :status: approved
   :tags: diagnostics, kconfig-SAFE_DATA_WRITE_CHECKS_OLD
   :refines: SD-TOP-004

   If ``CONFIG_SAFE_DATA_WRITE_CHECKS_OLD`` is enabled, ``safe_data_write()``
   shall verify the old payload contents before it overwrites them. A
   detected corruption shall be reported as an observe-only diagnostic event
   (statistics and callback). A detected corruption shall not change the
   result of the write.

Timing and execution-context safety (SD-TOP-005)
================================================

.. requirement:: Bounded wait for the lock
   :id: SD-REQ-014
   :status: approved
   :tags: timing, kconfig-SAFE_DATA_LOCK_TIMEOUT_MS
   :refines: SD-TOP-005

   If ``CONFIG_SAFE_DATA_LOCK_TIMEOUT_MS`` is more than 0, no API operation
   shall block on a container lock for longer than the configured bound. If
   the bound expires, the operation shall fail with ``-ETIMEDOUT``. The
   timeout shall be reported as a diagnostic event. After the lock holder
   releases the lock, the container shall remain fully usable.

.. requirement:: No ISR-context locking
   :id: SD-REQ-015
   :status: approved
   :tags: timing, defensive
   :refines: SD-TOP-005

   The locking entry points are not ISR-safe. If ``CONFIG_ASSERT`` is
   enabled, an assertion shall catch a call to them from interrupt context,
   so that the call does not cause undefined kernel behavior.

Defensive interface (SD-TOP-006)
================================

.. requirement:: Argument verification
   :id: SD-REQ-002
   :status: approved
   :tags: core, defensive
   :refines: SD-TOP-006

   Every API entry point shall reject missing required pointer arguments and
   zero-length payloads with ``-EINVAL``. A ``NULL`` lock pointer is not an
   error. It selects the lock-free single-context mode.

.. requirement:: Mutator contract enforcement
   :id: SD-REQ-008
   :status: approved
   :tags: operations, defensive
   :refines: SD-TOP-006

   A mutator that returns a positive value violates the transaction contract.
   For this return value, ``safe_data_update()`` shall:

   - treat the return value as an abort.
   - return ``-EINVAL``.
   - report the violation as a diagnostic event.

   This makes sure that a confused mutator can never commit by accident.

.. requirement:: Compile-time payload guards
   :id: SD-REQ-019
   :status: approved
   :tags: compile-time
   :refines: SD-TOP-006

   ``SAFE_CONTAINER_DEFINE`` shall:

   - reject zero-size payload types at compile time.
   - enforce an upper bound on the payload size. The configured tag strength
     sets this bound (CRC-8 ≤ 16 bytes, CRC-16 ≤ 256 bytes).

   A documented deviation path (``SAFE_CONTAINER_DEFINE_UNCHECKED``) bypasses
   only the size bound.

.. requirement:: Reduced API surface at the Strict level
   :id: SD-REQ-020
   :status: approved
   :tags: compile-time, kconfig-SAFE_DATA_LEVEL_STRICT
   :refines: SD-TOP-006

   - If ``CONFIG_SAFE_DATA_ALLOW_UNCHECKED_COMMIT`` is disabled, the unchecked
     reseal (``SAFE_COMMIT``/``safe_data_commit``) shall not be part of the
     compiled API surface.
   - If ``CONFIG_SAFE_DATA_GNU_EXTENSIONS`` is disabled, ``SAFE_SECTION``
     shall not be part of the compiled API surface.

   Each use of an excluded symbol shall fail at build time, not at run time.

Self-diagnosis (SD-TOP-007)
===========================

.. requirement:: Integrity-mechanism self-test
   :id: SD-REQ-017
   :status: approved
   :tags: diagnostics, kconfig-SAFE_DATA_SELFTEST
   :refines: SD-TOP-007

   ``safe_data_selftest()`` shall diagnose the integrity mechanism itself,
   with:

   - a known-answer test of the configured CRC backend.
   - a seal/corrupt/detect(/recover) round trip on a scratch container.

   The self-test shall not call the configured fault reaction, and it shall
   not pollute the statistics. On any failure, ``safe_data_selftest()``
   shall return ``-EFAULT``. If ``CONFIG_SAFE_DATA_SELFTEST_BOOT`` is enabled,
   the self-test shall run from ``SYS_INIT`` and panic on failure.

Requirement overview
====================

.. needtable::
   :types: requirement
   :columns: id, title, status, refines, tags
   :style: table
