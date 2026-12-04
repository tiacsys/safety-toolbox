# Offline twister fixture

This directory holds one committed twister run. With it, you can build the
generated test report and the traceability matrix without a toolchain (for
example for a demo). The directory keeps only `twister.json` and
`twister_report.xml`. The report reads exactly these two files. The build
directories of the scenarios and `twister.log` are not included. Thus the
"Execution Logs" section of the report shows "handler.log not found" for each
scenario.

## Provenance

- Run date: 2026-10-02T08:15:42+02:00
- Command (cwd = workspace root):
  `west twister -T safety-toolbox/tests -p native_sim/native/64 -O twister-out-toolbox-r5`
- Platform: `native_sim/native/64`
- Scenarios: `safe_data.api`, `safe_data.api.plain`, `safe_data.api.timeout`,
  `safe_data.api.strict` (tests/safe_data, 20 tests each) and
  `safe_data.fault.return`, `safe_data.fault.handler`, `safe_data.fault.panic`
  (tests/safe_data_fault, 2 tests each)
- Result: 75 passed, 11 skipped, 0 failed (86 test case results)
- safety-toolbox: `4cea72e00a3c7d6fd1b1e1b371e9fc42a7768ce4`
- Zephyr: `77e25d8f3cb2e94adb5a44426b98e088f1bef3fe` (`v4.4.0-13461-g77e25d8f3cb`).
  Nobody repeated this run against the upstream v4.4.1 that the standalone
  `west.yml` pins.
- Edited after the run (2026-10-02), so that the published files name no
  details of the local machine:
  - `environment.zephyr_version` in `twister.json` and the `version` property
    in `twister_report.xml` held a local tag name. They are now
    `v4.4.0-13461-g77e25d8f3cb`.
  - `environment.options.outdir` held the absolute output path. It is now
    `twister-out`.

  The test results did not change.

## Use

```sh
cmake -S <workspace>/safety-toolbox/doc -B build/doc \
  -DZDOCS_TWISTER_OUT=<abs path to>/safety-toolbox/doc/_fixtures/twister
```

## Refresh

1. Run twister again.
2. Copy `twister.json` and `twister_report.xml` from the new output directory
   over the two files here (`cp -p`).
3. Update the date, the command and the commit SHAs in this file.
4. Replace the machine details as "Provenance" describes. `outdir` becomes
   `twister-out`. The Zephyr version becomes the `git describe` of the Zephyr
   commit (`v4.4.0-…`).

Warning: a fixture is a snapshot. A live `west twister` run is the real
evidence.
