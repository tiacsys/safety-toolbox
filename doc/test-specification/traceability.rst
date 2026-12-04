Requirements Traceability
#########################

Test case → requirement mapping
===============================

.. needtable::
   :types: test_case
   :columns: id, title, suite, status, depends_on, verifies
   :style: table

Covered requirements
====================

Requirements that have at least one linked test case.

.. needtable::
   :filter: type == "requirement" and verifies_back
   :columns: id, title, verifies_back
   :style: table

Coverage gaps
=============

Requirements that no test case covers yet.

.. needtable::
   :filter: type == "requirement" and not verifies_back
   :columns: id, title
   :style: table

Implementation → requirement
============================

API symbols (``impl`` needs from the *API Traceability*) and the requirements
that they satisfy (``@satisfies`` in ``include/safe_data/safe_data.h``). Some
requirements constrain the whole API: argument verification, fault reaction,
bounded locking, the ISR check, serialized access, and the reduced API
surface. Each of these requirements is traced to each public symbol that
contains the behavior:

.. needtable::
   :types: impl
   :columns: id, title, depends_on, satisfies
   :style: table

Requirements satisfied by an API symbol:

.. needtable::
   :filter: type == "requirement" and satisfies_back
   :columns: id, title, satisfies_back
   :style: table

Requirements that no API symbol satisfies:

.. needtable::
   :filter: type == "requirement" and not satisfies_back
   :columns: id, title
   :style: table
