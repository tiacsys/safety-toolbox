Safe Data API — Requirement Specification
##########################################

This document gives the software requirements for the Safe Data API
(``CONFIG_SAFE_DATA``). The Safe Data API is a generic Zephyr facility that
protects variables and data structures. For each container, it uses an
integrity tag (CRC), an optional inverted shadow copy, and a mutex (the
container lock).

The specification has two tiers:

- **Top-level requirements** (``SD-TOP-…``) state the guarantees of the
  safety function. They tell what the API promises.
- **Detailed requirements** (``SD-REQ-…``): each one refines exactly one
  top-level requirement (``refines`` relation). They tell how the API
  delivers the promise.

Every requirement is a `sphinx-needs <https://sphinx-needs.readthedocs.io>`_
item with a stable ID. The test cases in the *Test Specification* link to the
detailed requirements through their ``verifies`` relation. The *Test Report*
links the observed results to the test cases. Together, these documents make
the traceability chain top-level requirement → detailed requirement → test
case → test result.

.. toctree::
   :maxdepth: 2

   top-level
   detailed

Specification consistency
=========================

Detailed requirements that refine no top-level requirement (this table must
be empty):

.. needtable::
   :filter: type == "requirement" and not refines
   :columns: id, title
   :style: table

Top-level requirements that no detailed requirement refines (this table must
be empty):

.. needtable::
   :filter: type == "top_requirement" and not refines_back
   :columns: id, title
   :style: table
