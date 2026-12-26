# usrsctp 0.9.6.0 Release Candidate: CI Design and Progress Register

**Status:** Living design and delivery register  
**Branch:** `ci-register` (created from `jasminsehic/usrsctp:master`)  
**Scope:** CI/build/test improvements required to make the 0.9.6.0 release candidate dependable and to preserve the project's supported build environments.  
**Last consolidated:** 2026-12-26

This document is the working source of truth for the CI improvement mission. Update the task status, evidence, decisions and definition-of-done checklist here as work progresses. A green workflow run alone does not close a task unless its stated outcome has been demonstrated.

---

## 1. Mission and intended outcome

Prepare the 0.9.6.0 release candidate with a CI system that gives maintainers clear, non-duplicated and trustworthy evidence that:

1. supported build systems and toolchains continue to configure, compile and install the library;
2. runtime smoke tests cover the broad supported platform set;
3. the expanded regression suite exercises the library's deeper behaviour on platforms/configurations that can support it;
4. platform-specific and historical SCTP communication coverage is not lost during the migration from Buildbot;
5. independent quality gates (static analysis, ABI compatibility and fuzzing) remain visible and independently diagnosable; and
6. the workflows, scripts, test labels and reports make it obvious what ran, where it ran, and what did not run.

The objective is not to run every test under every build system and every feature combination. That would create unnecessary runtime, duplicate execution and inconsistent platform-specific exceptions. The objective is to select deliberate coverage, make the selection explicit, and avoid treating a successful build as proof that runtime tests passed.

The CI work is part of release readiness, not a separate exercise in workflow tidiness. Any coverage reduction from the historical system must be identified and justified rather than happening accidentally.

## 2. Operating principles

- **Build compatibility and runtime testing are separate concerns.** A build-only job proves that a configuration can build; it does not prove the resulting stack works.
- **One clear owner for each responsibility.** Platform workflows may contain platform-specific commands, but should not independently invent different test-selection policies.
- **Do not run the same regression suite repeatedly just because the project has multiple build systems.** Build-system-specific checks are valid where they prove something distinct.
- **Broad smoke coverage; selective deep regression coverage.** Run quick runtime checks on as many supported platforms as practical. Run the full regression suite on a deliberate set of compatible platforms and feature configurations.
- **Preserve unique historical coverage.** The former Buildbot system exercised real SCTP communication examples as well as builds. Those behaviours must be inventoried before declaring the replacement complete.
- **Keep platform-specific work explicit.** QNX, Nintendo Switch/devkitPro, MinGW, MSVC/NMake, Apple SDK and BSD jobs have different capabilities. Do not hide those differences behind a misleading universal abstraction.
- **Prefer small shared scripts/actions.** Share logic where it removes real duplication; do not create a generic CI framework for its own sake.
- **Independent quality gates should fail independently.** ABI, static analysis and fuzzing should not be silently suppressed by an unrelated build/test failure.
- **Do not overstate coverage.** Report skipped, unsupported, build-only and test-executed configurations distinctly.
- **Keep this register current.** Each task needs status, evidence and an explicit DoD. Record decisions and rationale here when they change.

## 3. Current-state baseline and findings

This section records the state and findings established during the design discussion. It is a baseline to validate against the live branch before implementation; it is not a claim that all proposed architecture has already been implemented.

### 3.1 Release-candidate CI currently has multiple build/test paths

The release-candidate work has introduced a broader CI system than upstream master. The inspected components included:

- `.github/workflows/build-with-cmake.yml`
- `.github/scripts/build-unix.sh`
- `.github/scripts/build-devkitpro.sh`
- `CMakeLists.txt` and `programs/CMakeLists.txt`
- `meson.build`
- `configure.ac`, `Makefile.am`, `programs/Makefile.am`
- `programs/Makefile.nmake`

The important current responsibilities and overlaps are:

| Component | Current observed responsibility | Architectural issue / intended treatment |
|---|---|---|
| Autotools | Native Unix configure/build path; `programs/Makefile.am` currently registers only `test_getaddrs` in `TESTS`. | Keep as a supported build-system compatibility path. Do not expand it to the entire CTest suite without a portability audit. |
| `build-unix.sh` | Runs bootstrap/configure/make/distclean and then a CMake feature matrix with CTest. | It owns too many layers. Narrow it to the Autotools operation (including any platform-required install/metadata validation), or retain a clearly named platform entry point that delegates to distinct build/test steps. |
| CMake | Builds the library and the expanded regression test executables. | Preserve the broad build-compatibility matrix separately from selected runtime regression configurations. |
| CTest | Executes CMake-registered tests; current shared Unix path runs smoke tests for feature configurations and the expanded suite on the full IPv4+IPv6+invariants configuration. | Make CTest labels and test selection the common runtime-test policy where supported. |
| Meson | Separate build-system path with a small test set: `test_getaddrs`, `ekr_loop`, `ekr_loop_upcall`. The latter two are in the `smoke` suite. | Keep Meson as build-system compatibility. Its smoke invocation does not imply it runs `test_getaddrs` or the expanded CTest suite. |
| NMake | Native Windows build; its `test` target runs `ekr_loop` and `ekr_loop_upcall`. | Preserve as a distinct Windows build/test path; state clearly that this is smoke coverage. |
| MSVC CMake | Currently limited to two smoke tests by design. | Keep the limitation explicit; do not describe it as full regression coverage. |
| MinGW CMake | Has expanded test coverage/matrix work underway. | Audit and document actual runnable tests and platform limitations; target broad CTest coverage where supported. |
| Switch/devkitPro | `build-devkitpro.sh` handles the platform-specific cross-compilation/test preparation. | Retain as a platform-specific helper; call it from the platform-test workflow rather than making it a general build orchestrator. |
| QNX | Dedicated native build/test job. It has been paused temporarily in the current RC work while the CI architecture is being clarified. | Keep its configuration available while paused; resume only after its test discovery, execution and IPv4/IPv6 coverage are verified. |
| Apple SDK | Build-only library validation; no runtime tests in the observed path. | Report as build-only unless a viable test host/runtime is added. |

### 3.2 Existing orchestration overlap

The shared Unix script is not merely a build wrapper: it currently runs both Autotools and CMake/CTest. This creates ambiguity about which workflow owns CMake compatibility and which owns runtime testing.

Debian Forky was observed to perform a direct Autotools bootstrap/configure/build/install and pkg-config validation, then Meson configure/build/smoke, and later invoke `build-unix.sh`, which repeats Autotools before the CMake/CTest path. That duplicates Autotools work.

Ubuntu 24.04 and macOS use the shared script in Autotools-only mode; macOS uses `gmake`. Other Unix platforms use its full mode. This means the same script has materially different roles depending on environment variables and caller.

A recent concurrency issue also showed that Meson smoke tests using shared UDP ports must not run in parallel. The two Meson loop tests were therefore made serial in the RC work branch.

### 3.3 Upstream master comparison

The upstream baseline inspected was `sctplab/usrsctp` master at commit:

`c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7`

Upstream's `build-with-cmake.yml` is principally a build-compatibility workflow. Its matrix covers three operating systems (Ubuntu, macOS and Windows), two build types (Debug and RelWithDebInfo), and four boolean feature options (`sctp_invariants`, `sctp_inet6`, `sctp_inet`, `sctp_debug`): 96 combinations. Each configuration configures, builds and installs with CMake. The inspected upstream workflow does not invoke CTest.

At that baseline:

- `programs/CMakeLists.txt` had no `add_test` / test-property registrations for the expanded suite;
- `programs/Makefile.am` had no expanded `TESTS` / `check_PROGRAMS` suite;
- `meson.build` had no `test(...)` registrations;
- `programs/meson.build` was absent; and
- `programs/Makefile.nmake` had no `test:` target.

The RC therefore adds a distinct runtime-testing capability beyond upstream's original build-compatibility CI. Preserve the useful breadth of upstream's build matrix, but do not confuse those build combinations with regression-test coverage.

### 3.4 Historical Buildbot responsibilities

The former Buildbot dashboard and a detailed FreeBSD builder execution were reviewed from information supplied in earlier project discussions.

The dashboard builder list included:

- `CPP-Check`
- `freebsd`, `netbsd`, `openbsd`
- `osx`
- `Raspbian-ARM`
- `scan-build`
- `ubuntu`
- Windows MinGW 32-bit/64-bit and MSVC 32-bit/64-bit builders, including NMake variants.

A detailed FreeBSD builder example (build 63, commit `c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7`) ran bootstrap, configure, make, CMake configure/build, and example-program communication tests including:

- `ekr_loop`
- `ekr_loop_upcall`
- `st_client`
- `http_client`
- `http_client_upcall`

The examples exercised IPv4/IPv6 combinations, SCTP invariants, incorrect ports, callbacks and upcalls. This is important: historical Buildbot coverage included actual SCTP communication behaviour, not just compilation or isolated API regression tests.

The Buildbot master configuration, worker definitions and complete factory command lists were hosted outside the usrsctp source repository. The source repository contained the build systems and test/example programs invoked by those workers. The exact commands and coverage for every historical builder have not yet been recovered. Do not infer a complete historical matrix from the single detailed FreeBSD example.

Historical dashboard: http://buildbot.nplab.de:18010/#/console

### 3.5 Build-system origin and intent

- Autotools files date to 2011. The initial commit was [d37aa5e](https://github.com/sctplab/usrsctp/commit/d37aa5e5502a231cc63507308c2518f39d646f5b), titled “Initial versions. Not working, of course.” A follow-up [8e332e7](https://github.com/sctplab/usrsctp/commit/8e332e7c3557e0f6eff2dd728415c4471910ace4) explicitly addressed portability and building from a `make dist` generated tarball. This supports the conclusion that Autotools was intended as a portable Unix build/distribution path. No originating PR was identified.
- [Issue #135](https://github.com/sctplab/usrsctp/issues/135) records an Android build problem with an example using unavailable `pthread_cancel()` and a request to configure out programs. [Issue #130](https://github.com/sctplab/usrsctp/issues/130) requested pkg-config support for external consumers. These are supporting examples of downstream/platform build needs, not proof of a broader original design statement.
- Meson was introduced by [PR #300](https://github.com/sctplab/usrsctp/pull/300) in 2019. The PR explicitly covered Linux x86-64, Linux ARM cross-compilation, macOS, Android cross-compilation and Windows x86/x64 including MinGW. Its motivation and discussion support treating Meson as another portable build-system/cross-compilation option, not as a replacement regression framework.

### 3.6 Related RC changes and known state

The following changes were made in the RC work branch during this effort and should be reconciled with the live branch before the register's task statuses are changed:

- QNX workflow job paused while retaining its configuration.
- Meson `ekr_loop` and `ekr_loop_upcall` smoke tests set to `is_parallel: false` to avoid shared UDP-port collisions.
- The change was recorded in commit `ad9fe3f9b109e38e04fe98729a6a88efe013525f` (“Pause QNX and serialize Meson smoke tests”) on the RC work branch, not this register branch.
- Actions run `51945468990` was pending at the last recorded check. Its final result must be checked before claiming the serialization fix is validated.
- QNX IPv4/IPv6 test execution and CTest-driven test discovery remain to be verified after the job is resumed.
- Earlier work has expanded CTest registration and platform coverage, including Windows/MinGW and devkitPro work. Exact current per-platform test counts must be taken from live workflow output, not assumed from the intended target of approximately 43 tests.


### 3.7 Authoritative program and test inventory (source-derived baseline)

This inventory is taken from the live `feature/windows-ctest-coverage` tree after PR #63 was squashed. It records what the build files and workflow definitions register or invoke. It does **not** claim that every configured command has passed in a recent run. Actual per-platform discovery, execution and pass counts must be attached from Actions evidence before the inventory is considered complete.

#### CMake / CTest canonical inventory

`programs/CMakeLists.txt` is the canonical CTest registration source. With IPv4 enabled, the full registration has **33 CTest cases: 2 smoke and 31 regression**.

**Smoke (2)**

| CTest name | Executable | Purpose / distinction |
|---|---|---|
| `test_ekr_loop` | `ekr_loop` | Local SCTP loop/association and data-path smoke test. |
| `test_ekr_loop_upcall` | `ekr_loop_upcall` | Corresponding loop test using the socket upcall/event integration. |

**Regression (31)**

| Area | CTest names |
|---|---|
| Address, lifecycle and timer | `test_getaddrs` (registered only when `sctp_inet=ON`), `test_libmgmt`, `test_timer` |
| Stream reset and AF_CONN reentrancy | `test_reset_unordered`, `test_reset_multiple`, `test_sync_conninput_reentrancy`, `test_unaccepted_callback`, `test_reset_multiple_thresholds` |
| Callback reentrancy modes | `test_callback_reentrancy_getsockopt`, `test_callback_reentrancy_get_events`, `test_callback_reentrancy_assoc_down` |
| Socket-close races | `test_close_race_input`, `test_close_race_timer`, `test_close_race_listen` |
| Receive callback and Forward-TSN races/accounting | `test_recv_callback_deadlock`, `test_forward_tsn_callback_race`, `test_forward_tsn_accounting`, `test_iforward_tsn_accounting_r1`, `test_iforward_tsn_accounting_r2` |
| Iterator callback dispatch | `test_iterator_callback_dispatch` |
| Unaccepted-socket/child-close lifecycle | `test_unaccepted_callback_close_race_nothreads`, `test_unaccepted_callback_close_race_threaded`, `test_unaccepted_callback_close_child_nothreads`, `test_unaccepted_callback_close_unaccepted_child_nothreads`, `test_unaccepted_callback_close_unaccepted_child_threaded`, `test_unaccepted_callback_listener_close_then_child_close_nothreads`, `test_unaccepted_callback_listener_close_then_child_close_threaded` |
| Blocking receive and partial delivery | `test_blocking_receive_abandonment_interleave_zero`, `test_partial_delivery_race_ordered`, `test_partial_delivery_race_unordered`, `test_partial_delivery_race_blocking` |

The 20 tests in the pthread-dependent portion are built/registered only when `NOT WIN32 OR MINGW`. Native MSVC therefore has the 11 portable regression cases plus the 2 smoke cases (13 total when IPv4 is enabled; 12 when `sctp_inet=OFF)). POSIX and MinGW can include the full 31 regression cases. `test_getaddrs` is omitted when IPv4 is disabled. These are source-derived registration counts, not proof that each platform run discovered or passed them.

#### Other CMake program targets: buildable does not mean tested

The common CMake program-target list also builds examples which are not registered as CTest tests by this file:

- `chargen_server_upcall`
- `client`, `client_upcall`
- `daytime_server`, `daytime_server_upcall`
- `discard_server`, `discard_server_upcall`
- `echo_server`, `echo_server_upcall`
- `ekr_client`, `ekr_peer`, `ekr_server`
- `rtcweb`
- `tsctp`, `tsctp_upcall`

The CMake target list also builds `http_client`, `http_client_upcall` and `st_client`. They are not ordinary CTest cases: they require a remote SCTP service and are covered by the opt-in remote-lab workflow described below. The test executables such as `test_getaddrs`, `test_libmgmt`, `test_timer` and the dedicated regression programs are listed in the CTest inventory above.

#### Build-system-specific test registration and execution

| Path | Registered / invoked tests | Current meaning and limitation |
|---|---|---|
| CMake / CTest | 33 cases in the full IPv4-enabled configuration: 2 smoke + 31 regression. | Canonical regression inventory. Pthread-dependent cases are omitted on native MSVC; `test_getaddrs` is omitted when IPv4 is disabled. |
| Autotools | `TESTS = test_getaddrs` in `programs/Makefile.am`. | One Autotools check test. Do not infer that Autotools runs the CTest regression suite. |
| Meson | `test_getaddrs` (default suite); `ekr_loop` and `ekr_loop_upcall` in suite `smoke`. | The current `meson test --suite smoke` invocation runs the two loop tests, not `test_getaddrs`. The two loop tests are marked `is_parallel: false` because they share UDP resources. |
| NMake | `nmake /f Makefile.nmake test` runs `ekr_loop.exe` and `ekr_loop_upcall.exe`. | Two smoke tests, on both x64 and x86 in the current Windows workflow. Other example targets being built do not mean they are run. |
| devkitPro / Switch | The helper enumerates generated CTest JSON and builds a Switch application for each selected test. Current workflow runs the full `all` manifest for IPv4 + invariants and a separate `smoke` manifest for IPv4 standard. | Workflow asserts 35 total invocations: 33 from the full manifest plus 2 smoke invocations. Both configurations are IPv4-only; this is not IPv6 coverage. The 35 figure is invocations across two configurations, not 35 unique CTest names. |
| QNX | The workflow definition contains a CTest invocation, but the QNX job is currently guarded by `if: \${{ false }}`. | No current QNX test execution can be claimed while paused. |
| Apple SDK | Library build for iOS/tvOS/watchOS. | Build-only in the current workflow; no runtime tests are run on those SDK targets. |

#### Current workflow execution policy (configured intent)

- **Unix platform helper**: `.github/scripts/build-unix.sh` first runs Autotools bootstrap/configure/build/distclean. Unless `AUTOTOOLS_ONLY=1`, it then builds six CMake feature configurations, runs the two CTest smoke tests in each, and runs the CTest regression label once for the full IPv4 + IPv6 + invariants configuration. This helper therefore still combines Autotools, CMake and CTest responsibilities.
- **Main CMake matrix**: `.github/workflows/build-with-cmake.yml` defines 12 configurations (six feature combinations in Debug and RelWithDebInfo) across Ubuntu, macOS and Windows. Its CTest command has no label filter, so it attempts the complete registered test set for each configuration. IPv4-disabled configurations omit `test_getaddrs`; native Windows omits the pthread-dependent group. This overlaps with the Unix helper's CMake/CTest work and is a concrete item for the orchestration redesign.
- **Dedicated Windows job**: the explicit MSVC x86 CMake step runs `ctest -L smoke` (two cases). NMake x64 and x86 each run the two loop smoke programs through the NMake `test` target. MinGW x64 and x86 each build six feature configurations, run smoke tests in each, and run `-L regression` on the full IPv4 + IPv6 + invariants configuration. The MinGW full configuration can register 31 regression cases.
- **Switch job**: builds the CTest-selected applications into NROs and invokes them through switch2pc. It currently selects IPv4-only configurations; the workflow's 35 total invocations are split across the full and smoke manifests as above.
- **Remote lab job**: guarded by `vars.SCTP_LAB_ENABLED == 'true'`, so it is opt-in and not normal always-on coverage. It runs `st_client` once and runs both `http_client` and `http_client_upcall` against IPv4 and IPv6 service addresses. For each HTTP client it tests a successful request plus expected failures for a wrong SCTP port and wrong UDP encapsulation port, on both address families (12 HTTP client invocations total, plus `st_client`). Defaults in the workflow are IPv4 `10.0.11.80`, IPv6 `2003:a:e03:d411::80`, UDP port `9899`, SCTP port `80`; repository variables can override them. The gate being opt-in means its presence is not evidence it ran.
- **Static analysis in the current CMake matrix**: Cppcheck and Clang scan-build run on the Ubuntu full-feature Debug configuration. Cppcheck consumes the CMake compile database and uploads its report; scan-build wraps a separate CMake build with `scan-build --status-bugs`. These are analysis gates, not runtime tests.

#### Historical Buildbot communication and analysis coverage

The recovered detailed FreeBSD Buildbot build (build 63 at upstream commit `c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7`) ran the local loop examples `ekr_loop` and `ekr_loop_upcall`, plus the remote communication clients `st_client`, `http_client` and `http_client_upcall`. The HTTP clients exercised IPv4 and IPv6 exchanges with the remote SCTP service; the upcall variant exercised the event/upcall receive path rather than the callback receive path. `st_client` exercised the externally supplied UDP transport with `AF_CONN` and `usrsctp_conninput`. Historical logs showed these remote clients could time out/fail; their historical presence must not be described as consistently green.

The Buildbot dashboard also listed separate `CPP-Check` and `scan-build` builders. `scan-build` is Clang static analysis, not a test executable or runtime test. Recovered logs show `scan-build16 --status-bugs ...`; the complete historical command, checker configuration and exact analysed target set remain unknown. The current GitHub Actions workflow uses Cppcheck and `scan-build --status-bugs`, but equivalence to the old worker configuration has not been established.

The current opt-in remote-lab workflow is a concrete modern execution path for the three historical clients, but it is not automatically enabled. The old Buildbot endpoint addresses are historical evidence; the current workflow defaults to those same addresses but their present reachability and server configuration must be verified in an enabled run.

#### Inventory rules

1. Keep separate rows for executable built, test registered, test invoked, test passed and test skipped. These are different facts.
2. Record the exact build system, platform/architecture, feature flags, CTest labels, test names and counts for each run.
3. Treat remote SCTP client tests as integration tests with external service dependencies, not local smoke tests.
4. Treat Cppcheck and scan-build as static-analysis gates, never as runtime tests.
5. Record the distinction between unique test names and repeated invocations across configurations.
6. Do not claim a test ran from a workflow definition alone. Confirm it from CTest output, a manifest, or decoded job logs.
7. Update this section whenever test registration, build-system test commands, workflow selection or platform exclusions change.

---

## 4. Target architecture

The proposed separation is by responsibility, not by operating system alone. Platform-specific jobs remain where necessary, but the test policy and reporting should be consistent.

### 4.1 Proposed workflow ownership

| Workflow | Primary responsibility | Expected contents | Must not become |
|---|---|---|---|
| `.github/workflows/build-with-cmake.yml` | Upstream-style CMake build compatibility | CMake configure/build/install matrix across supported OS/build types/feature combinations. Keep the broad matrix (currently 96 upstream combinations) where practical. | The place where every configuration runs the full regression suite. |
| `.github/workflows/build-systems.yml` (proposed name) | Non-CMake build-system compatibility | Autotools and Meson configure/build/install; build-system-specific validation such as pkg-config checks. | A second copy of the common regression suite. |
| `.github/workflows/buildbot.yml` (proposed name) | Runtime platform coverage replacing historical Buildbot | Broad platform smoke tests; selected full CTest regression runs; historical SCTP communication examples; platform-specific runtime tests. | A hidden mixture of unrelated build-compatibility matrices and independent quality gates. |
| `.github/workflows/abi-compatibility.yml` | ABI compatibility | Compare a fixed released baseline with the candidate using an ABI tool such as `abidiff`, with reproducible build inputs. | A test whose baseline silently changes with the branch. |
| `.github/workflows/static-analysis.yml` | Static analysis | Cppcheck and Clang scan-build; consider clang-tidy only if useful and maintainable. | A prerequisite that prevents unrelated CI gates from running. |
| `.github/workflows/cifuzz.yml` | Fuzzing | Build fuzz targets and run the configured fuzzing integration independently. | A workflow whose presence is mistaken for proof that fuzz targets executed successfully. |

Names are proposals, not a requirement to split files if the actual workflow boundaries prove clearer another way. The important requirement is explicit ownership and independent failure reporting.

### 4.2 Proposed scripts and reusable actions

- Narrow `.github/scripts/build-unix.sh` to a clearly named Autotools helper such as `build-autotools.sh`, once CMake/CTest ownership has moved out. It should own bootstrap/configure/build and any required install or package metadata validation, not a hidden CMake matrix.
- Integrate Debian Forky's pkg-config/install validation into the single Autotools execution so it does not build Autotools twice.
- Keep `.github/scripts/build-devkitpro.sh` as the Switch-specific helper. Invoke it from the platform runtime workflow.
- Add a CTest helper only if it genuinely centralises repeated test selection, timeout, output and reporting behaviour. Do not add a wrapper that merely renames a one-line command.
- Use `.github/actions/` composite actions only for setup or execution sequences that are genuinely repeated and stable. Avoid premature generic abstractions.

### 4.3 Test taxonomy

Use consistent names, labels and reporting to distinguish:

1. **Build-only:** configure/build/install succeeds. No runtime claim.
2. **Smoke:** quick runtime check of basic operation, suitable for broad platform coverage. Existing examples include `ekr_loop` and `ekr_loop_upcall`; address/API checks may be included where they are genuinely smoke-level.
3. **Regression:** expanded CTest suite covering deeper API and protocol behaviours, including recently added regression cases such as `test_reset_unordered`, `test_reset_multiple`, `test_sync_conninput_reentrancy`, `test_unaccepted_callback` and `test_callback_reentrancy`.
4. **Platform-specific:** tests requiring a platform SDK, OS behaviour, cross-toolchain, network setup or hardware/runtime peculiarities.
5. **Historical communication coverage:** SCTP communication examples and endpoint scenarios inherited from Buildbot, including the client/server examples where they remain applicable.

The exact labels should be standardised in CMake/CTest and used consistently in workflow invocations. A test should not be called “full” unless the run actually discovers and executes the complete intended set. Test discovery count, executed count, skipped count and failures should be visible.

### 4.4 Coverage strategy

- Keep broad build-only feature compatibility in the CMake matrix.
- Run smoke checks across the broadest practical native platform matrix.
- Run the expanded regression suite on a deliberate set of platforms/configurations where the tests are supported.
- Select a canonical full-feature regression configuration (the current Unix path uses IPv4 + IPv6 + SCTP invariants) and make the selection explicit.
- Do not run all 43-ish regression tests in every CMake feature-matrix combination without evidence that the cost and compatibility are justified.
- Do not claim that MSVC, Apple SDK, Switch or QNX has full coverage merely because its library builds.
- Where a platform cannot run a test, record the reason and the alternative coverage. Unsupported is not the same as passed.

### 4.5 Relationship to libtorrent CI

The inspected libtorrent RC_2_1 workflows provide useful structural examples: separate ABI, Cppcheck, CIFuzz and OS-specific workflows, plus selective reusable composite actions. The ABI workflow's fixed released baseline → candidate build → `abidiff` sequence is a useful pattern.

Do not copy libtorrent's structure literally. Its Linux/macOS workflows combine build and test execution, and its primary build-system mix (Boost.Build plus CMake) differs from usrsctp's Autotools/CMake/Meson/CTest and historical Buildbot requirements. The design here should avoid platform-specific drift in test selection by centralising the test taxonomy and CTest policy.

---

## 5. Numbered delivery tasks and definitions of done

Statuses use **Not started**, **In progress**, **Blocked**, or **Done**. A task is Done only when every DoD item is satisfied and evidence is recorded below. Subtasks can be tracked in the task's evidence section or in follow-up commits/PRs.

### 1. Establish and maintain the authoritative CI inventory

**Outcome:** A maintained, evidence-backed inventory of every CI workflow/job and every program/test relevant to build, smoke, regression, historical communication and static-analysis coverage.

**Why:** The same executable can be built by several build systems but run by only one, while other programs are registered only in CTest or depend on a remote SCTP service. Without recording those distinctions, a workflow can look comprehensive while silently omitting historical behaviour or repeating tests unnecessarily.

**Definition of done**
- [ ] Every workflow and job on the active release-candidate development branch is listed with OS/architecture/toolchain, build system, feature flags, build/install steps, test command, test level and gating conditions.
- [ ] Every program target is classified as build-only example, local smoke test, regression test, remote integration test or analysis tool.
- [ ] The CMake/CTest inventory lists every registered test name, its label, platform/build guards, and conditional registration (including the IPv4-only `test_getaddrs` case).
- [ ] Autotools, Meson, NMake, MinGW, MSVC, Switch and QNX test registration/execution are recorded separately; no cross-build-system coverage is inferred.
- [ ] Historical Buildbot `st_client`, `http_client`, `http_client_upcall`, `ekr_loop`, `ekr_loop_upcall`, Cppcheck and scan-build responsibilities are mapped to current equivalents or explicitly marked as gaps.
- [ ] Remote endpoint dependencies, opt-in conditions, expected-failure cases and address-family coverage are documented.
- [ ] Duplicate builds/tests, parallelism/resource conflicts, inconsistent names and build-only versus runtime-test confusion are identified.
- [ ] Configured intent is distinguished from actual discovery, execution, pass, skip and failure evidence.
- [ ] The inventory is checked against live workflow/source files and representative successful run logs; unknown historical details remain explicitly unknown.

**Initial status:** In progress (source-derived test inventory added in Section 3.7; complete per-job run evidence and historical worker details remain outstanding).

### 2. Separate build compatibility from runtime-test orchestration

**Outcome:** Clear ownership for CMake, Autotools, Meson and platform runtime testing.

**Why:** The current Unix helper combines Autotools, CMake feature-matrix builds and CTest. This makes workflow ownership unclear and contributes to duplicate work.

**Definition of done**
- [ ] CMake build compatibility is owned by the CMake workflow.
- [ ] Autotools and Meson compatibility are explicit build-system jobs.
- [ ] Runtime smoke/regression policy is owned by the platform-test workflow or a clearly shared test helper.
- [ ] Platform-specific commands remain explicit and are not forced into an inappropriate common abstraction.
- [ ] No workflow relies on an undocumented side effect of another script to run its tests.
- [ ] Workflow/job names describe what they actually validate.

**Initial status:** Not started (architecture agreed; implementation pending).

### 3. Preserve and clarify the upstream-style CMake compatibility matrix

**Outcome:** Broad CMake configure/build/install coverage remains independently visible.

**Why:** Upstream master uses a 96-configuration CMake matrix as build-compatibility coverage. The RC's added runtime testing should complement, not accidentally replace or narrow, that purpose.

**Definition of done**
- [ ] The intended OS, build-type and feature-option matrix is documented.
- [ ] All supported matrix combinations configure, build and install, or have a documented platform-specific exclusion.
- [ ] Build-only jobs do not imply runtime-test coverage.
- [ ] Matrix changes are justified by compatibility evidence and release needs.
- [ ] Workflow output identifies the effective feature configuration.

**Initial status:** Not started (upstream baseline inspected; RC implementation needs live audit).

### 4. Make Autotools execution single-pass and self-contained

**Outcome:** One clear Autotools execution per intended platform job, including install and package metadata validation where required.

**Why:** Debian Forky currently performs Autotools directly and then invokes a shared script that repeats Autotools. The shared script also hides CMake/CTest work behind an Autotools-looking name.

**Definition of done**
- [ ] The Autotools helper owns only Autotools operations and explicitly required validation.
- [ ] Debian Forky's bootstrap/configure/build/install and pkg-config checks run once.
- [ ] No caller repeats the same Autotools build through a second helper invocation.
- [ ] Ubuntu and macOS Autotools-only paths continue to work, including macOS `gmake`.
- [ ] Native Unix platforms that need CMake/CTest invoke those responsibilities explicitly elsewhere.
- [ ] Autotools `TESTS` is not expanded to the full CTest suite without a separate compatibility audit.
- [ ] Logs clearly distinguish Autotools configure, build, install and package metadata checks.

**Initial status:** Not started (duplication identified; proposed narrowing/rename agreed).

### 5. Define Meson as a build-system compatibility path with deterministic smoke execution

**Outcome:** Meson configure/build and its own registered smoke tests run consistently without port collisions or misleading coverage claims.

**Why:** Meson is a portability/cross-compilation build-system option, not the project's expanded regression framework. Its current smoke suite includes the two loop tests, while `test_getaddrs` is registered separately.

**Definition of done**
- [ ] Meson configure/build coverage is explicit for each selected platform.
- [ ] The workflow states which Meson tests are in the `smoke` suite and which are not.
- [ ] Tests sharing UDP ports are serialised or otherwise isolated.
- [ ] The decision whether `test_getaddrs` belongs in Meson smoke is documented and reflected in execution.
- [ ] Meson smoke results are not reported as execution of the expanded CTest regression suite.
- [ ] Debian/Ubuntu/macOS Meson paths do not cause duplicate unrelated builds.

**Initial status:** In progress (loop-test serialisation committed on the RC work branch; Actions validation pending at last check).

### 6. Recover and preserve historical Buildbot coverage

**Outcome:** A documented migration map from historical Buildbot responsibilities to GitHub Actions jobs/tests.

**Why:** Buildbot covered real SCTP communication scenarios, not just compilation. The master/worker configuration was external to this repository, and only part of the historical builder execution has been recovered so far.

**Definition of done**
- [ ] The historical builder list is recorded, including BSD, macOS, Raspberry Pi ARM, Ubuntu, Windows MinGW/MSVC/NMake, Cppcheck and scan-build.
- [ ] Available historical commands and test examples are mapped to current equivalents.
- [ ] The FreeBSD build-63 communication-test sequence is accounted for.
- [ ] Missing historical worker details are explicitly marked unknown rather than inferred.
- [ ] Each still-relevant historical behaviour has a current test/job owner or a documented reason for retirement.
- [ ] The migration has no unexplained loss of communication, callback, upcall, IPv4 or IPv6 coverage.

**Initial status:** In progress (builder list and detailed FreeBSD example recovered; other worker factories still need investigation).

### 7. Standardise test taxonomy, registration, naming and reporting

**Outcome:** A consistent smoke/regression/platform-specific test model across CTest and platform workflows.

**Why:** Inconsistent names and test discovery make it difficult to compare platform coverage or tell whether a job ran the intended tests.

**Definition of done**
- [ ] CTest labels consistently identify smoke and regression tests (and any further agreed categories).
- [ ] Workflow test invocations use the same taxonomy and naming conventions.
- [ ] Autotools, Meson and NMake test names are clear and consistent with the workflow naming policy where applicable.
- [ ] Each test run reports discovered, executed, skipped and failed counts.
- [ ] Test timeouts and failure output are consistently useful.
- [ ] A green job cannot conceal that its intended tests were not discovered or were skipped.

**Initial status:** Not started (taxonomy proposed; implementation audit required).

### 8. Establish broad, honest smoke coverage across supported platforms

**Outcome:** Fast basic runtime validation on the broadest practical native platform matrix.

**Why:** Build compatibility alone cannot establish that the library starts, communicates or handles basic operations correctly on a platform.

**Definition of done**
- [ ] Each supported platform is classified as smoke-tested, build-only, or explicitly unsupported for runtime testing.
- [ ] Smoke tests are selected consistently where the platform supports them.
- [ ] The historical loop/client/server behaviours are mapped to current smoke tests.
- [ ] Platform-specific limitations and required network setup are documented.
- [ ] The workflow reports the exact tests run on each platform.
- [ ] No platform is described as smoke-tested when it only compiled the library.

**Initial status:** Not started (existing smoke paths identified; full matrix needs verification).

### 9. Establish a canonical expanded CTest regression run

**Outcome:** A dependable full regression run on selected compatible platforms/configurations, with clear evidence of the complete intended suite.

**Why:** The RC adds substantially more regression coverage than upstream master. It should be exercised deliberately without multiplying the entire suite across every build-only feature combination.

**Definition of done**
- [ ] The canonical regression feature configuration is explicit (currently the full IPv4 + IPv6 + SCTP invariants configuration is the leading candidate).
- [ ] The expected test inventory is enumerated from actual CTest registration, not an assumed count.
- [ ] The full suite executes on the designated platforms.
- [ ] New regression cases, including reset, callback and reentrancy cases, are included where compatible.
- [ ] Any excluded test/platform combination has a recorded technical reason.
- [ ] CI output proves discovery and execution counts match the intended suite.
- [ ] The suite is stable, with flaky tests and resource/port collisions resolved rather than hidden by retries.

**Initial status:** In progress (expanded suite exists in RC work; exact per-platform execution and count require fresh verification).

### 10. Complete Windows coverage by toolchain, without conflating the levels

**Outcome:** Explicit and verified Windows coverage for MinGW, MSVC and NMake according to each toolchain's capabilities.

**Why:** These are distinct build environments with different compatibility and runtime constraints. A passing MinGW regression run does not prove MSVC or NMake ran the same suite.

**Definition of done**
- [ ] MinGW test discovery and execution are inventoried, with a documented path to the broad regression suite (target approximately 43 tests where supported).
- [ ] Required Windows compatibility headers/helpers are reviewed for correct ownership and reuse; do not move code into `platform_helpers.h` merely for superficial consolidation.
- [ ] MSVC's current two-test smoke scope is explicit and either retained with rationale or expanded based on demonstrated compatibility.
- [ ] NMake build and its two smoke tests are separately reported.
- [ ] IPv4/IPv6 feature combinations are recorded for each toolchain.
- [ ] Each Windows job reports exact discovered/executed/skipped tests.
- [ ] No toolchain's coverage is inferred from another toolchain's result.

**Initial status:** In progress (Windows expansion work exists; current state needs revalidation).

### 11. Complete Nintendo Switch/devkitPro coverage and establish its limits

**Outcome:** A stable Switch build/test path with an explicit inventory of what can and cannot execute, including IPv6 feasibility.

**Why:** Switch uses a distinct devkitPro environment. CI success needs to mean more than a successful cross-compile, and unsupported tests must not be silently counted as coverage.

**Definition of done**
- [ ] The Switch compatibility inventory identifies platform/API gaps affecting each test.
- [ ] IPv4 and IPv6 support/limitations are established from the actual SDK/runtime, not assumed.
- [ ] The build helper and workflow have clear ownership and minimal duplication.
- [ ] Every test that can run under the available environment is executed and reported.
- [ ] Tests that cannot run are listed with the specific missing API/runtime capability.
- [ ] Experimental emulator/runtime jobs are retained only if they provide repeatable value and do not destabilise standard CI.
- [ ] The workflow does not claim the full desktop regression suite if it runs only a subset.

**Initial status:** In progress (devkitPro expansion and emulator experiments have occurred; a systematic compatibility inventory remains required).

### 12. Resume and complete QNX coverage using CTest-driven discovery/execution

**Outcome:** QNX runs a clear, repeatable test set with explicit IPv4 and IPv6 coverage and correct test discovery.

**Why:** QNX previously stood out because its test discovery/execution path was not aligned with the CTest-driven model used elsewhere. Its job was paused while the architecture and test orchestration were being clarified.

**Definition of done**
- [ ] The QNX job is re-enabled after its blocking issues are resolved.
- [ ] QNX uses CTest-driven test discovery/execution for the registered compatible tests.
- [ ] IPv4 and IPv6 configurations are both exercised where the QNX stack and build support them.
- [ ] Any sockaddr/layout compatibility additions are validated against the QNX ABI and do not introduce an unjustified library soname change.
- [ ] The exact QNX test inventory and skipped tests are reported.
- [ ] The QNX job is stable across repeated runs and does not rely on accidental test ordering.
- [ ] The job is green on the intended release-candidate commit.

**Initial status:** Blocked / paused (job intentionally disabled in the RC work branch pending completion of this design and validation).

### 13. Verify remaining platform coverage and close gaps

**Outcome:** BSD, macOS, Raspberry Pi ARM, OpenIndiana/Solaris, GNU Hurd and other supported environments have an explicit build/test level and reliable execution.

**Why:** The platform matrix is broader than the default Ubuntu/Windows/macOS runners. The replacement must preserve platform support while being honest about which tests each environment can execute.

**Definition of done**
- [ ] FreeBSD, NetBSD, OpenBSD and DragonFlyBSD build/test paths are inventoried.
- [ ] macOS native and Apple SDK paths are distinguished (runtime tests versus SDK build-only).
- [ ] Raspberry Pi ARMv7, OpenIndiana/Solaris and GNU Hurd paths are inventoried.
- [ ] Each platform's build system, feature flags, smoke tests and regression tests are recorded.
- [ ] Missing tests are either enabled or documented with a concrete technical limitation.
- [ ] Platform-specific failures are not hidden by a generic success status.

**Initial status:** Not started (platforms identified; complete current matrix verification pending).

### 14. Make workflow orchestration deterministic and remove accidental overlap

**Outcome:** Predictable job dependencies, concurrency, timeouts and resource use, without test collisions or unnecessary repeated work.

**Why:** The Meson UDP-port collision demonstrated that tests which appear independent can share resources. The Debian Autotools duplication demonstrated that orchestration can repeat work unintentionally.

**Definition of done**
- [ ] Each workflow/job has a clear trigger and responsibility.
- [ ] Independent quality gates run independently where appropriate.
- [ ] Job dependencies are used only when a real prerequisite exists.
- [ ] Tests sharing ports, files, interfaces or other resources are serialised or isolated.
- [ ] Duplicate builds are removed where doing so does not create fragile artifact coupling.
- [ ] Timeouts, cancellation and concurrency groups are deliberate and documented.
- [ ] Logs identify the build/test stage that failed.
- [ ] The final design avoids unnecessary generic scripts/actions.

**Initial status:** In progress (Meson serialization fix made on RC work branch; broader orchestration audit pending).

### 15. Establish independent static-analysis coverage

**Outcome:** Cppcheck and Clang scan-build (and any deliberately selected additional analysis) run as identifiable quality gates.

**Why:** Historical Buildbot had Cppcheck and scan-build builders. These are not substitutes for runtime tests and should not disappear during workflow restructuring.

**Definition of done**
- [ ] Cppcheck has an independently visible workflow/job.
- [ ] Clang scan-build has an independently visible workflow/job.
- [ ] Tool versions, configuration and analysed source scope are reproducible.
- [ ] Findings and suppressions are reviewable; suppressions are not added merely to make CI green.
- [ ] Failures are distinguishable from build/test failures.
- [ ] Any additional analyser (for example clang-tidy) has a clear value proposition before adoption.

**Initial status:** Not started (historical responsibilities identified; workflow ownership to be confirmed).

### 16. Establish ABI compatibility checking against a fixed release baseline

**Outcome:** Candidate ABI changes are compared with a stable released baseline and reported independently.

**Why:** The 0.9.6.0 release candidate must not accidentally break the library ABI. A fixed baseline makes the comparison meaningful and repeatable.

**Definition of done**
- [ ] The baseline release/version and build configuration are explicitly fixed.
- [ ] Baseline and candidate libraries are built with compatible toolchain/options.
- [ ] An ABI comparison tool such as `abidiff` is run.
- [ ] ABI changes are surfaced with actionable output and reviewed.
- [ ] Baseline updates require an explicit decision and register entry.
- [ ] The workflow runs independently of unrelated test jobs.

**Initial status:** Not started (pattern reviewed from libtorrent; usrsctp baseline/tooling decision pending).

### 17. Verify CIFuzz/fuzzing as an independent quality gate

**Outcome:** Fuzz targets are built and the intended fuzzing checks execute with visible results.

**Why:** Fuzzing covers classes of malformed-input and state-space behaviour that ordinary regression tests do not. A workflow file alone is not evidence that fuzzing ran.

**Definition of done**
- [ ] The current CIFuzz integration and its trigger conditions are inventoried.
- [ ] The intended fuzz targets are listed and shown to build.
- [ ] CI output demonstrates that fuzz execution occurred, or explicitly reports why it did not.
- [ ] Failures are independently visible and actionable.
- [ ] Fuzzing configuration does not create unnecessary diagnostic or CI machinery.
- [ ] The release candidate has a recorded result for the agreed fuzzing gate.

**Initial status:** Not started (independent workflow identified as an architectural requirement; live integration needs verification).

### 18. Define and enforce the 0.9.6.0 CI release gate

**Outcome:** A single documented set of CI evidence required before the release candidate is considered CI-ready.

**Why:** Without a release gate, a collection of green jobs can still leave important gaps: build-only jobs mistaken for tests, skipped QNX jobs, missing historical communication coverage, or unexecuted regression cases.

**Definition of done**
- [ ] Required build-compatibility jobs are listed.
- [ ] Required smoke platforms are listed.
- [ ] Required full-regression platforms/configurations and expected test counts are listed.
- [ ] Historical communication tests and platform-specific requirements are accounted for.
- [ ] Static analysis, ABI and fuzzing requirements are stated.
- [ ] Paused/unsupported jobs have explicit release decisions and rationale.
- [ ] All required checks pass on the same identified release-candidate commit.
- [ ] The register records commit SHA, workflow run links, results, exceptions and outstanding risks.
- [ ] No task is marked Done based only on intended configuration; actual run evidence is attached.

**Initial status:** Not started (depends on completion of the preceding inventory and coverage tasks).

---

## 6. Decisions and rationale log

| ID | Decision / conclusion | Rationale and evidence | Status |
|---|---|---|---|
| D-01 | Preserve upstream's broad CMake matrix as build compatibility, not as regression coverage. | Upstream master has a 96-configuration CMake build/install matrix and no CTest invocation in the inspected workflow. | Agreed |
| D-02 | Separate build-system compatibility from runtime-test orchestration. | Current `build-unix.sh` mixes Autotools, CMake matrix and CTest; Debian Forky repeats Autotools. | Agreed |
| D-03 | Do not expand Autotools `TESTS` to all CTest tests without a portability audit. | Current Autotools registration is intentionally small; tests may have platform/API constraints. | Agreed |
| D-04 | Treat Meson as an additional portable build system, not a full regression framework. | PR #300's stated platform/cross-compilation scope and current small test registrations. | Agreed |
| D-05 | Run broad smoke tests and selective full regression tests. | Avoid duplicate suite execution across every feature combination while retaining broad runtime coverage. | Agreed |
| D-06 | Preserve historical Buildbot communication coverage in the migration. | Detailed FreeBSD builder ran loop and client/server communication examples; Buildbot was not build-only. | Agreed |
| D-07 | Keep Switch/devkitPro as a platform-specific path. | Its cross-toolchain and runtime constraints differ from native desktop platforms. | Agreed |
| D-08 | Pause QNX while the CTest and IPv4/IPv6 path is resolved; retain its configuration. | Existing job needed clarification and should not report partial/unclear coverage as complete. | Implemented on RC work branch; revalidation required |
| D-09 | Serialise the two Meson loop smoke tests. | They share UDP resources and can collide when run concurrently. | Implemented on RC work branch; Actions validation required |
| D-10 | Use libtorrent CI as a source of patterns, not a template to copy. | Independent ABI/static/fuzz workflows and reusable actions are useful; its build/test ownership differs. | Agreed |\n| D-11 | Keep executable targets, registered tests, workflow invocations and passed test results as separate inventory facts. | Live CMake, Meson, Autotools and NMake files demonstrate that programs can be built without being registered or run; remote tests also depend on opt-in external services. | Agreed |

## 7. Progress and evidence ledger

Update this section as work lands. Prefer commit and workflow-run links over prose claims.

| Date | Item | Evidence | Result / follow-up |
|---|---|---|---|
| 2026-12-26 | CI architecture and current-state inventory discussion | This register; upstream baseline `c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7` | Initial design consolidated; validate against current RC branch before implementation. |
| 2026-12-26 | QNX job paused and Meson loop tests serialised on RC work branch | Commit [ad9fe3f](https://github.com/jasminsehic/usrsctp/commit/ad9fe3f9b109e38e04fe98729a6a88efe013525f); [Actions run 51945468990](https://github.com/jasminsehic/usrsctp/actions/runs/51945468990) | Run was pending at last check; confirm final status. Changes are not part of this register branch unless separately merged/cherry-picked. |
| 2026-12-26 | Register branch created from fork master | `ci-register` | This document is the first register entry. |\n| 2026-12-26 | PR #63 consolidated to one commit | [`54fd29d`](https://github.com/jasminsehic/usrsctp/commit/54fd29d13a39db1f2dc850c191be898d74b3ae75) | Replaced the 41-commit PR head with one commit containing the identical final tree and the original PR base as its parent. PR remains open; new CI development can proceed as additional commits. |\n| 2026-12-26 | Added source-derived program/test inventory | [PR #63 branch](https://github.com/jasminsehic/usrsctp/tree/feature/windows-ctest-coverage); Section 3.7 | Recorded 33 CTest registrations, build-system-specific test paths, legacy Buildbot examples and analysis tools, and the opt-in remote-lab workflow. Per-platform execution evidence is still required. |

## 8. Open questions that require evidence before final decisions

1. **Per-run regression evidence:** The live CMake source currently registers 33 CTest cases in the IPv4-enabled full configuration (2 smoke, 31 regression); native MSVC excludes 20 pthread-dependent cases, and `test_getaddrs` is conditional on IPv4. The remaining question is the exact discovered/executed/skipped result on each platform and configuration. Do not carry forward the earlier approximate target of 43 without evidence.
2. **Meson smoke scope:** Should `test_getaddrs` join the Meson smoke suite, or remain a separately invoked test? Decide based on the intended taxonomy and actual behaviour.
3. **Historical Buildbot detail:** Can more worker logs or factory definitions be recovered for NetBSD, OpenBSD, macOS, Raspberry Pi ARM, Ubuntu and Windows? Until then, only the known builder list and detailed FreeBSD run are confirmed.
4. **Regression platform set:** Which platforms can reliably execute the full CTest suite, and which should run a defined subset?
5. **Windows compatibility helper ownership:** Which declarations belong in the existing `platform_helpers.h`, and which are specific compatibility shims? Decide based on semantic ownership, not line-count consolidation.
6. **Switch IPv6:** Which IPv6 tests are technically possible under the actual devkitPro/libnx networking stack and CI runtime?
7. **QNX feature matrix:** Can both IPv4 and IPv6 be built and tested in the QNX environment, and what exact CTest subset is supported?
8. **ABI baseline:** Which released version and build options provide the stable ABI comparison baseline?
9. **Fuzzing gate:** What exact CIFuzz targets, triggers and execution evidence are required for the release candidate?

Do not resolve these questions by assumption. Record the evidence and decision in Sections 6 and 7.

## 9. Change-control rules for this register

- Keep the numbered task IDs stable. Add new tasks at the end; do not renumber existing tasks when one is completed.
- Update a task's status only when its evidence supports the status.
- For every completed task, record the relevant commit(s), workflow run(s), exact test/build results and any accepted exclusions.
- If scope or architecture changes, add a decision-log entry with the reason and update affected task DoD items.
- Keep this document focused on the 0.9.6.0 release-candidate CI mission. Do not turn it into a general project roadmap.
- The register is a design and progress record; it does not itself implement, enable or merge any CI changes.
