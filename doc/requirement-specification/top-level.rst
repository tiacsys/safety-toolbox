Top-Level Requirements
######################

The seven top-level requirements state *what* the Safe Data API guarantees at
the level of the safety function. Detailed requirements (``SD-REQ-…``, see
:doc:`detailed`) refine each top-level requirement. The detailed requirements
state *how* the API delivers the guarantee. Test cases verify each detailed
requirement individually.

.. top_requirement:: Integrity detection by construction
   :id: SD-TOP-001
   :status: approved
   :tags: detection

   All data that the Safe Data API protects shall be sealed with an integrity
   tag. The integrity of protected data shall be verified before the data goes
   to the application. This makes sure that corruption of the payload, the
   shadow copy, or the stored tag is detected before corrupted data can be
   used.

.. top_requirement:: Consistent modification
   :id: SD-TOP-002
   :status: approved
   :tags: consistency

   Every modification of protected data shall be atomic with respect to
   concurrent access. Every modification shall leave the container in a
   sealed, verifiable state. No reader shall be able to observe a torn,
   half-applied, or stale-tagged modification.

.. top_requirement:: Single-fault recovery
   :id: SD-TOP-003
   :status: approved
   :tags: recovery

   If redundant storage is configured, the API shall:

   - recover protected data from any single-copy fault.
   - report the faults that exceed the recovery capability. The API shall
     never mask these faults or "repair" them by fabrication.

.. top_requirement:: Fault reaction and observability
   :id: SD-TOP-004
   :status: approved
   :tags: diagnostics

   Every integrity-relevant event shall be observable by the application or by
   a health monitor. The control-flow reaction to unrecoverable faults shall be
   configurable, to match the safety concept of the integrating system.

.. top_requirement:: Timing and execution-context safety
   :id: SD-TOP-005
   :status: approved
   :tags: timing

   If bounded blocking is configured, API operations shall provide bounded
   blocking behavior. Misuse from an illegal execution context shall be caught,
   so that it does not cause undefined kernel behavior.

.. top_requirement:: Defensive interface
   :id: SD-TOP-006
   :status: approved
   :tags: defensive

   The API shall reject invalid use at the earliest possible binding time:

   - at compile time, where the rejection is expressible at compile time.
   - otherwise, at run time with a defined error code.

   The API shall make it possible to reduce the API surface for certified
   builds.

.. top_requirement:: Self-diagnosis of the integrity mechanism
   :id: SD-TOP-007
   :status: approved
   :tags: diagnostics

   The integrity mechanism itself shall be diagnosable. A self-test shall
   detect:

   - a defective tag computation.
   - defective detection logic.
   - defective recovery logic.

Refinement overview
===================

.. needtable::
   :types: top_requirement
   :columns: id, title, refines_back
   :style: table
