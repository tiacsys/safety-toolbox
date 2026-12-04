# Safe Data API — Test Specification (Doxygen)

This page is the Doxygen rendering of the annotated `ZTEST()` functions of
the Safe Data API test application (`tests/safe_data`). The group hierarchy
models the test structure:

- **Safe Data API Tests** (`all_tests`)
  - **Safe Data Test Suites** (`safe_data_tests`)
    - **Safe Data Test Application** (`safe_data_module`, one group for each test application)
      - ztest suite **`safe_data`** (one Doxygen group for each `ZTEST_SUITE()`)

The Sphinx test specification reads the XML output of this build with the
`testmodule` directive. The directive turns every test case into a traceable
sphinx-needs item.
