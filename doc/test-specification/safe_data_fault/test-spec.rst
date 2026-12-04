Safe Data Fault-Reaction Test Application
#########################################

This page gives all test cases of the ``tests/safe_data_fault`` test
application. The build generates them from the Doxygen XML of the annotated
sources of the application (module group ``safe_data_fault_module``). Each
scenario selects one unrecoverable-fault reaction (return, handler, panic).
The tests cause a fault or an ISR-context call on purpose. For this reason,
they are not in the main test application.

.. testmodule:: safe_data_fault_module
   :module: tests/safe_data_fault
