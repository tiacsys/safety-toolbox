# Safe Data API

The Safe Data API is a generic Zephyr facility. It protects a variable or a
data structure with an integrity tag (CRC), an optional shadow copy, and a
mutex (the container lock). As a result, the design guarantees data integrity
*by construction*. The integrity does not depend on a developer who must
remember to call the correct function at the correct time.

The repository is also a self-contained example of safety evidence that is
generated and auditable. The build renders its requirements, annotated tests
and twister results into four documents (see `doc/README.md`). These documents
are a requirement specification, a test specification, a test report and a
traceability matrix. The published documentation is at
<https://tiacsys.github.io/safety-toolbox/>. At this time, it does not include
the test report.

## Why

In a safety-critical context, SEUs, stack overflow, rogue DMA, or bugs can
corrupt RAM and stored values. A container keeps the payload together with an
integrity tag. It also serializes every access. As a result:

* Every mutation reseals the tag atomically. The tag can never become stale.
* Every read verifies the payload before it gives the data to the caller.
* If the container finds corruption, it **recovers** the payload (from the
  shadow copy) or reports the corruption through a **configurable** reaction.
  The reaction is to return an error, to call a handler, or to panic. Thus the
  reaction is not always a hard panic.

## Layout

```
include/safe_data/safe_data.h   typed macros + core prototypes
src/safe_data.c                 type-erased core (one audited copy of the logic)
Kconfig, CMakeLists.txt          Zephyr module wiring
zephyr/module.yml
samples/config_guard            copy-in/out style; corruption -> recover defaults
samples/transaction             atomic RMW, scoped section, shadow recovery
samples/producer_consumer       two threads share one struct; lock prevents torn reads
tests/safe_data                 ztest suite (incl. a concurrency test)
tests/safe_data_fault           fault-reaction and ISR-misuse tests
doc/                            requirements, test specification, test report
affirmatrix.yaml                evidence case configuration (see below)
.github/workflows/docs.yml      CI: build the documentation, publish to Pages
west.yml                        standalone workspace manifest
```

## Usage

```c
#include <safe_data/safe_data.h>

struct system_config { int temperature; bool fan_enabled; };

SAFE_CONTAINER_DEFINE(safe_config, struct system_config);
static struct safe_config cfg;

void init(void)
{
    struct system_config v = { .temperature = 25 };
    SAFE_INIT(&cfg);          /* init mutex + seal current contents */
    SAFE_WRITE(&cfg, &v);     /* install a value + reseal           */
}
```

### Read and write (copy semantics: no code touches the storage directly)

```c
struct system_config local;
if (SAFE_READ(&cfg, &local) == 0) {       /* validated snapshot */
    local.temperature = 90;
    SAFE_WRITE(&cfg, &local);              /* install + reseal   */
}
```

### Atomic read-modify-write (callback transaction)

`SAFE_UPDATE` holds the container lock for the full transaction. If the
transaction is successful, `SAFE_UPDATE` reseals the tag. If the mutator
returns an error, `SAFE_UPDATE` **rolls back** the change and returns the
error. If the shadow copy is not enabled, no rollback occurs.

```c
static int bump(void *payload, void *user)
{
    struct system_config *c = payload;
    c->temperature += *(int *)user;
    return (c->temperature > 125) ? -ERANGE : 0;   /* abort -> rollback */
}

int delta = 5;
SAFE_UPDATE(&cfg, bump, &delta);
```

### Scoped section (plain-C access, automatic reseal and unlock)

`SAFE_SECTION` is the easy-to-use replacement for the original idea "checkout a
pointer / remember to update". But `SAFE_SECTION` holds the container lock for
the full block. At the end of the block, it reseals the tag automatically.

```c
SAFE_SECTION(&cfg, p) {        /* p is a struct system_config * */
    p->temperature = 90;
    p->fan_enabled = (p->temperature > 85);
}                              /* tag resealed, lock released here */
```

> CAUTION: Do not use `return` or `goto` to leave a `SAFE_SECTION` block.
> These statements skip the reseal and the unlock. `break` and `continue`
> leave the block correctly.

### Two threads that share a container

By default, each container has its own mutex (the container lock). This lock
serializes every access. As a result, a reader thread can never see a
half-finished update from a writer thread. Each `SAFE_READ` snapshot is
internally consistent, and its CRC is valid.

For a demo that you can run, see `samples/producer_consumer`. In this demo, a
producer uses `SAFE_UPDATE` to change a struct with several fields and an
invariant (`sum == x + y`). At the same time, a consumer uses `SAFE_READ` to
verify snapshots. The invariant holds on every read.

### Reseal after an external change

If an audited low-level path writes the storage directly, `SAFE_COMMIT`
reseals the current payload under the container lock. It computes the tag
again and refreshes the shadow copy:

```c
SAFE_COMMIT(&cfg);   /* recompute the integrity tag in place */
```

## Configuration (Kconfig)

| Option | Default | Meaning |
|--------|---------|---------|
| `SAFE_DATA` | n | Enables the library (selects `CRC`). |
| `SAFE_DATA_LEVEL_BASIC` / `_LEVEL_ENHANCED` / `_LEVEL_STRICT` | BASIC | Preset for the integrity level. ENHANCED implies the shadow copy and the statistics. STRICT also implies the boot self-test and the verification before a write. STRICT also removes `SAFE_COMMIT` and `SAFE_SECTION` from the API surface. You can override each implied option individually. |
| `SAFE_DATA_CRC32_IEEE` / `_CRC16_CCITT` / `_CRC8_CCITT` | CRC32 | Algorithm for the integrity tag. A compile-time bound links the tag strength to the payload size (CRC-8 ≤ 16 B, CRC-16 ≤ 256 B). |
| `SAFE_DATA_LOCKING` | y | Puts a `k_mutex` (the container lock) in each container and serializes access. If only one context uses a container, you can disable this option to remove the mutex. Then the caller is responsible for mutual exclusion. |
| `SAFE_DATA_LOCK_TIMEOUT_MS` | 0 | Maximum time to take the container lock. If this time expires, the operation returns `-ETIMEDOUT`. The library counts and reports this event. 0 = wait forever. |
| `SAFE_DATA_REDUNDANT` | n | Keeps an inverted shadow copy of the payload. This option enables recovery and RMW rollback (2× payload RAM). |
| `SAFE_DATA_STATS` | n | Global counters for faults and recoveries, read with `safe_data_stats_get()`. This is the observability interface for a health monitor. |
| `SAFE_DATA_WRITE_CHECKS_OLD` | n | Verifies the old payload before a write overwrites it. This option only observes: the library reports corruption, but the write still succeeds. |
| `SAFE_DATA_SELFTEST` (+ `_SELFTEST_BOOT`) | n | Gives `safe_data_selftest()`: a known-answer test of the CRC and a seal/corrupt/detect/recover round trip. `_BOOT` runs the self-test from `SYS_INIT`. If the self-test fails, the system panics. |
| `SAFE_DATA_ALLOW_UNCHECKED_COMMIT` | y (n at STRICT) | Keeps `SAFE_COMMIT` (reseal without verification) in the API surface. |
| `SAFE_DATA_GNU_EXTENSIONS` | y (n at STRICT) | Keeps `SAFE_SECTION` (statement expressions, `__typeof__`) in the API surface. |
| `SAFE_DATA_FAULT_RETURN` / `_FAULT_HANDLER` / `_FAULT_PANIC` | RETURN | The control-flow reaction to an *unrecoverable* fault. Independently of this reaction, a callback that you register with `safe_data_fault_handler_register()` gets **all** integrity events (recoveries, timeouts, overwrites, clamped mutator returns). The callback can run while the container lock is held. Thus the callback must not block and must not access safe containers. |

Return codes:

* `0`: success.
* `-EILSEQ`: unrecoverable corruption.
* `-EINVAL`: invalid arguments.
* `SAFE_DATA_RECOVERED` (`-EAGAIN`): a fault that the shadow copy can correct.
  The meaning depends on the function:
  * From `safe_data_verify()`, it means *recoverable*. This function only
    verifies. It does not touch the payload.
  * From `safe_data_verify_repair()`, it means *repaired in place*. This
    function runs with the container lock held. The read, update and
    `SAFE_SECTION` operations call it internally.

## Workspace

The repository is its own west manifest (`west.yml`). The manifest adds only
two projects: Zephyr at a release tag and the zdocs documentation engine.

To make the workspace, run these commands:

```sh
west init -m https://github.com/tiacsys/safety-toolbox.git toolbox-ws
cd toolbox-ws
west update
west zephyr-export
pip install -r zephyr/scripts/requirements.txt
```

Run all the commands below from the workspace root (`toolbox-ws/`).

## Build and run (native_sim)

The samples are self-contained applications. Each sample adds this repository
as a module itself. If your host is 64-bit and has no 32-bit multilib (for
example aarch64), use `native_sim/native/64` in place of `native_sim`.

```sh
# atomic read-modify-write, scoped section, shadow recovery
west build -p always -b native_sim -d build/transaction \
     safety-toolbox/samples/transaction
build/transaction/zephyr/zephyr.exe          # Ctrl-C to stop (idles after main)

# two threads sharing one protected struct
west build -p always -b native_sim -d build/producer_consumer \
     safety-toolbox/samples/producer_consumer
build/producer_consumer/zephyr/zephyr.exe    # Ctrl-C to stop (idles after main)
```

## Tests

There are two test applications and eight twister scenarios. `tests/safe_data`
runs in five scenarios (default, detection-only without the shadow copy,
bounded locking, kernel error checks as assertions, and the STRICT preset).
`tests/safe_data_fault` runs in three
scenarios, one for each reaction to an unrecoverable fault (return, handler,
panic):

```sh
west twister -T safety-toolbox/tests -p native_sim -O twister-out
```

The twister output directory is also the input for the generated test report
(see `doc/README.md`). The report build gets this directory as
`-DZDOCS_TWISTER_OUT=<dir>`. If you do not have a toolchain, pass the committed
fixture `doc/_fixtures/twister`. After a new run, pass the output directory of
that run.

## Use the module

Add the repository to your own manifest. As an alternative, give it on the
command line:

```sh
west build -b <board> <app> -- -DEXTRA_ZEPHYR_MODULES=<path to safety-toolbox>
```

## Evidence case configuration (`affirmatrix.yaml`)

`affirmatrix.yaml` is the configuration of the affirmatrix evidence-graph tool
for this repository. affirmatrix builds a hash-anchored graph from the
requirement to the API symbol, the test case and the test outcome. Then it
seals an evidence package over this graph. The file holds only invocation
parameters. No value in the file goes into a hash. Relative paths resolve
against the file.

- `case: ./case` is the case lineage. This is a nested git worktree on the
  orphan branch `case`. It holds the graph records, the review events and the
  sealed packages. Each commit on this branch is a store act of the case owner.
  The branch stays local and is not pushed. `.gitignore` ignores `/case/`.
- `implementation: toolbox` names this checkout as the implementation.
  `repositories:` names this checkout as `toolbox`.
- The `export:` and `doxygen:` paths under `producer:` point to a documentation
  build of this commit. This build is in a directory next to the repository
  (`../bdoc-toolbox-r6/deploy/`). The paths point to these files:
  - the `needs.json` exports of the requirement specification, the API
    traceability and the test specification
  - the Doxygen XML of the API and of the test sources.

  To use the file, build the documentation (see `doc/README.md`) into such a
  directory. As an alternative, change the paths.
- The file names no test run. affirmatrix gets a twister run as a bundle on
  its command line.

The module build, the tests and the documentation build do not read this file.

## Limitations and notes

* If locking is enabled (the default), containers are for **thread context**.
  Code in an ISR must not take the mutex. For data that threads *and* ISRs
  share, use a spinlock-based variant (future work). As an alternative, copy
  the data under the lock from a thread.
* With `CONFIG_SAFE_DATA_LOCKING=n`, the API makes no blocking calls. Then you
  can use the API from a single context, for example one ISR. But then the API
  gives no mutual exclusion. Thus two contexts must not use the same container
  at the same time.
* Fill the full payload before you call `SAFE_INIT`. The tag covers all
  `sizeof(payload)` bytes, padding included. `SAFE_INIT` does not set the
  struct to zero. Thus, initialize the instance to zero (for example, make it
  `static`), so that the padding has a defined value.
* Without `SAFE_DATA_REDUNDANT`, there is no rollback buffer. Thus, a mutator
  that returns an error must not change the payload before it returns. Do all
  verification before the first change to the payload.
* The shadow-copy scheme detects and recovers a *single* corrupted copy. The
  library reports a simultaneous double fault as unrecoverable.
