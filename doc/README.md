# Safe Data API — Documentation

Six documents make the traceability chains
**requirement → test case → test result** and **requirement → API symbol**,
and the rendered API reference.
The [zdocs](https://github.com/tiacsys/zdocs) engine builds them. zdocs is a
Zephyr module that the `west.yml` of this repository declares. Each document
is declared once in [`documents.yaml`](documents.yaml). zdocs derives all
cross-document links from this file.

| Document (registry id) | Source | Content |
|---|---|---|
| Requirement Specification (`requirement-specification`) | `requirement-specification/*.rst` | `SD-TOP-…` / `SD-REQ-…` sphinx-needs requirements, written in these files |
| Test Specification (`test-specification`) | the annotated `ZTEST()` sources, through `dox-safe-data-testspec` | one `TC_…` test case for each ZTEST. Each test case `verifies` requirements. |
| Test Report (`test-report`) | twister output (`twister_report.xml`, `twister.json`) | one `TR-…` result for each scenario × test case. Each result is `result_of` its test case and `covers` its requirements. |
| API Traceability (`api-traceability`) | the `@satisfies` in `include/safe_data/safe_data.h`, through `dox-safe-data-api` | one `IMPL-<symbol>` need for each annotated API symbol. Each need `satisfies` requirements. |
| API Reference (`dox-safe-data-api`) | `include/`, `src/`, `README.md` | Doxygen rendering of the API |
| Test Sources (`dox-safe-data-testspec`) | `tests/safe_data/src/main.c`, `tests/safe_data_fault/src/main.c` | Doxygen rendering of the annotated tests. Its XML is the input of the test specification. |

## How the chain is built

1. **Requirements are rst.** `requirement-specification/` contains the
   requirements as sphinx-needs directives. This directory is the only place
   where the requirements are edited. The registry key `doxygen_tag:` also
   makes zdocs publish them as a Doxygen tag file
   (`deploy/html/requirement-specification/needs.tag`).
   As a result, a `\verifies SD-REQ-…` in a test resolves against the real
   requirement and links to its page.
2. **Tests contain their own traceability.** Every `ZTEST()` has a Doxygen block:

   ```c
   /**
    * @brief Init seals the payload and verification passes
    * ...
    * @testid{TC_SAFE_DATA_INIT_AND_VERIFY}
    * @verifies SD-REQ-001
    * @verifies SD-REQ-003
    * @active
    */
   ZTEST(safe_data, test_init_and_verify)
   ```

   `@testid` is the stable need id. `@verifies` is a native Doxygen command
   (one UID for each line). `@active` / `@draft` / `@obsolete` is the status.
   If a `@verifies` names a requirement that does not exist, the build
   **fails** ("Reference to unknown requirement").
3. **Doxygen, then Sphinx.** `dox-safe-data-testspec` renders the tests to
   XML. Doxygen groups model the `ZTEST` macros. There is one group for each
   ztest suite, nested under the group of the test application.
   `dox/safe-data-testspec/groups.dox` and the test sources define these
   groups. In the test specification, `.. testmodule:: safe_data_module`
   turns every test function into a `test_case` need.
4. **Twister results.** In the test report, `.. testreport::` and
   `.. twisterinfo::` read the twister output directory. They emit one
   `test_result` need for each scenario × test case.
5. **The API side.** Public functions and macros use `@satisfies SD-REQ-…` in
   the header to name the requirements that they implement. A requirement on
   the whole API (argument verification, locking, fault reaction) is traced
   to each public symbol that contains the behavior. In the API traceability,
   `.. symbolneeds::` turns each symbol into an `impl` need with `satisfies`
   links. As a result, a requirement shows "satisfied by" next to "verified
   by". A misspelled UID also fails the build here.
6. **Kconfig dependencies.** Some tests only run, and some symbols only
   exist, under a Kconfig option. On such a test or symbol,
   `@kconfig_depends{CONFIG_…}` (one for each condition) fills the
   `depends_on` field of the need. This field explains the scenario skips in
   the report.
7. **Traceability matrix.** `test-specification/traceability.rst` renders:

   - test case → requirement.
   - the covered requirements.
   - the **coverage gaps**.
   - the implementation half: symbol → requirement, the satisfied
     requirements, and the requirements that no symbol satisfies.

   The matrix needs no twister run.

## Build

Run these commands from the workspace root. For `west init`, see the
top-level `README.md`.

```sh
# 1. produce the twister results the test report is built from
west twister -T safety-toolbox/tests -p native_sim -O twister-out

# 2. configure and build all documents; doc-check runs at the end
cmake -S safety-toolbox/doc -B build/doc
cmake --build build/doc
```

The output is the deploy tree `build/doc/deploy/html/<registry id>/`.
Serve it from `build/doc/deploy/html/`. The cross-document links assume the
`base_url` from `documents.yaml` (`http://localhost:8000/`).

Useful cache options:

- `-DZDOCS_TWISTER_OUT=<dir>`: the twister output directory. The default is
  `<workspace>/twister-out`. If you have no toolchain, use the committed
  fixture: `-DZDOCS_TWISTER_OUT=<workspace>/safety-toolbox/doc/_fixtures/twister`
  (see its `README.md`).
- `-DZDOCS_DOC_BASE_URL=<url>`: the URL under which the deploy tree is served.
- `-DSAFE_DATA_DOC_TEST_REPORT=OFF`: the build does not include the test
  report, so no twister run is necessary. The build uses a copy of the
  registry without `test-report` (written to `<build>/registry/documents.yaml`).
  As a result, no other document links to the test report. The CI workflow
  (`.github/workflows/docs.yml`) builds this way. The default is `ON`.

Useful targets:

- `doc-index`: the stage-1 index of every document.
- `<id>-html`: a single Sphinx document.
- `<id>`: a single Doxygen document.
- `doc-check`: verify an existing deploy tree again.
- `clean-docs`

## Conventions

- **New requirement:** In `requirement-specification/detailed.rst`, add a
  `.. requirement::` with an `SD-REQ-…` id and a `:refines:` link to its
  top-level requirement. Then refer to it from tests with `@verifies`.
- **New test:** Give the `ZTEST()` a Doxygen block with these items:
  - `@brief`.
  - a description.
  - `@testid{TC_<SUITE>_<NAME>}`.
  - one `@verifies` for each requirement.
  - a status command.
- **New test application:**
  1. Give it a module group (`@defgroup <app>_module`, `@ingroup safe_data_tests`).
  2. Nest each ztest suite group into the module group.
  3. Add its `src/` to `dox/safe-data-testspec/Doxyfile.in`.
  4. Add a page with `.. testmodule:: <app>_module` to the test specification.
- **Result ids:** `TR-<platform>-<scenario>-<test case id>`.
