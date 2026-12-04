Safe Data API — Test Specification
###################################

This document gives the test cases for the Safe Data API. The build generates
the content from the annotated ``ZTEST()`` functions in two steps:

#. Doxygen renders the test sources into XML. Doxygen groups model the ztest
   macros: one group for each test application, and one nested group for each
   ztest suite.
#. The ``testmodule`` directive turns each test function into a sphinx-needs
   ``test_case`` item. The item has the ``@testid``, ``@verifies`` (→
   ``verifies`` links into the *Requirement Specification*), and status
   annotations of the test function.

.. toctree::
   :maxdepth: 2

   safe_data/test-spec
   safe_data_fault/test-spec
   traceability

.. toctree::
   :hidden:

   xref-test
