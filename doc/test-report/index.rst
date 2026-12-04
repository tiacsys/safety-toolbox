Safe Data API — Test Report
############################

This document gives the test results for the Safe Data API. The results come
from the twister output (``twister_report.xml``). Each test case that ran
becomes a sphinx-needs ``test_result`` item. The item has a ``result_of`` link
to its test case in the *Test Specification*. It also has ``covers`` links to
the requirements that the test case verifies.

A ``skipped`` result means that the mechanism of the test is not part of the
configuration of that scenario. For example, the recovery tests are skipped in
the ``plain`` scenario. The lock-timeout test is skipped outside the
``timeout`` scenario. For all scenarios, see the scenario table in the test
specification.

The results come from two test applications:

- ``tests/safe_data`` (scenarios ``safe_data.api.*``).
- ``tests/safe_data_fault`` (scenarios ``safe_data.fault.*``, one scenario for
  each unrecoverable-fault reaction).

Test run
========

.. twisterinfo:: twister.json

Results: Safe Data Test Application
====================================

.. testreport:: twister_report.xml
   :module: safe_data.api

Results: Safe Data Fault-Reaction Test Application
===================================================

.. testreport:: twister_report.xml
   :module: safe_data.fault
