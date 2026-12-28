# usrsctp 0.9.6.0 Release Candidate: CI Design and Progress Register

**Status:** Living design and delivery register  
**Branch:** `ci-register` (created from `jasminsehic/usrsctp:master`)  
**Scope:** CI/build/test improvements required to make the 0.9.6.0 release candidate dependable and to preserve the project's supported build environments.  
**Last consolidated:** 2026-12-28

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
- **Approval before adding workflow YAML files.** Before creating any additional `.yml` or `.yaml` workflow files under `.github/workflows/` (or otherwise expanding the workflow-file count), ask Jasmin for explicit approval. Do not add another workflow file until that approval is given; first consider whether the change belongs in an existing workflow.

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
| Meson | Separate build-system path; the live definition registers `test_getaddrs` only. The current workflow configures and compiles Meson but does not invoke `meson test`. | Keep Meson as build-system compatibility. Do not claim loop smoke or API test execution unless a Meson test command is added. |
| NMake | Fork-specific native Windows build; its `test` target runs `ekr_loop` and `ekr_loop_upcall` for x86 and x64. Upstream master has no NMake `test:` target or NMake Actions workflow. | Preserve as a distinct Windows build/test path; state clearly that this is smoke coverage. |
| MSVC CMake | Currently limited to two smoke tests by design. | Keep the limitation explicit; do not describe it as full regression coverage. |
| MinGW CMake | Has expanded test coverage/matrix work underway. | Audit and document actual runnable tests and platform limitations; target broad CTest coverage where supported. |
| Switch/devkitPro | One job currently cross-builds the library and CTest-derived `.nro` applications, then executes them through `switch2pc`; 35 invocations passed in the latest run. | Keep the platform-specific adapter, but split build and execution into separate jobs with an artifact handoff. The combined job is a convenience, not a technical requirement. |
| QNX | Dedicated QNX 8.0 CMake cross-build and QEMU execution through `setup-qnx`. It uses CTest discovery and ran all 34 registered tests, including `test_integration_clients`, in the latest run. | Keep QNX in the CMake build workflow for toolchain/build validation; a separate integration workflow job can own this result if desired. |
| Apple SDK | Build-only library validation; no runtime tests in the observed path. | Report as build-only unless a viable test host/runtime is added. |

### 3.2 Existing orchestration overlap

The shared Unix script is not merely a build wrapper: it currently runs both Autotools and CMake/CTest. This creates ambiguity about which workflow owns CMake compatibility and which owns runtime testing.

Debian Forky currently performs a direct Autotools bootstrap/configure/build/install and pkg-config validation, then Meson configure/build, and later invokes `build-unix.sh`, which repeats Autotools before the CMake/CTest path. That duplicates Autotools work. Neither the Debian nor Ubuntu path invokes `meson test`.

Ubuntu 24.04 and macOS use the shared script in Autotools-only mode; macOS uses `gmake`. Other Unix platforms use its full mode. This means the same script has materially different roles depending on environment variables and caller.

An earlier design discussion treated the two loop programs as Meson smoke tests and recorded a serialization change. The live candidate branch does not register those programs as Meson tests and does not invoke `meson test`; that earlier serialization note is not evidence of current Meson test execution. If Meson smoke tests are added later, shared UDP-port use will need to be considered.

### 3.3 Upstream master comparison

The upstream baseline inspected was `sctplab/usrsctp` master at commit:

`c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7`

Upstream's `build-with-cmake.yml` is principally a build-compatibility workflow. Its matrix covers three operating systems (Ubuntu, macOS and Windows), two build types (Debug and RelWithDebInfo), and four boolean feature options (`sctp_invariants`, `sctp_inet6`, `sctp_inet`, `sctp_debug`): 96 combinations. Each configuration configures, builds and installs with CMake. The inspected upstream workflow does not invoke CTest.

At that baseline:

- `programs/CMakeLists.txt` had no `add_test` / test-property registrations for the expanded suite;
- `programs/Makefile.am` had no expanded `TESTS` / `check_PROGRAMS` suite;
- `meson.build` had no `test(...)` registrations;
- `programs/meson.build` was absent; and
- Upstream `programs/Makefile.nmake` builds `ekr_loop` and `ekr_loop_upcall` but has no `test:` target; upstream Actions has no NMake workflow. The fork's `feature/windows-ctest-coverage` branch added the `test` target and invokes it for x86 and x64, so that smoke coverage is fork-specific.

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
- `Coverity`.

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

### 3.6 Previous RC changes and current-branch reconciliation

Earlier design discussions recorded a QNX pause and Meson loop-test serialization. Those notes describe an earlier working branch, not the current PR #782 candidate state verified for this inventory.

On the current candidate head:
- QNX is conditionally enabled only when ACCEPT_QNX_LICENSE is true. It is absent from the sampled PR #782 run. Its workflow uses explicit manual test invocations, not CTest.
- Meson registers test_getaddrs only. The current Ubuntu/Debian workflow configures and compiles Meson but does not invoke meson test; there are no Meson loop smoke tests to serialize in this branch.
- The current Switch helper builds 31 registered CTest applications and the sampled run executed 31/31 successfully.
- The current POSIX CMake inventory is 31 tests with IPv4, 30 without. The helper's regression label selects 25; three registered tests are unlabelled.
- The latest evidence used for this reconciliation is PR #782 head de062d2b644ffbfafadfa4021147ae3752cb4fd0 and Cross-platform CI run 51777187909. The separate ABI and CIFuzz runs are recorded in Section 3.7.

### 3.7 Verified live inventory for the release-candidate branch

**Source revision:** PR #782, head `de062d2b644ffbfafadfa4021147ae3752cb4fd0`, based on upstream master `c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7`.

**Primary execution evidence:** [Cross-platform CI run 51777187909](https://github.com/sctplab/usrsctp/actions/runs/51777187909), with separate [ABI run 51777187847](https://github.com/sctplab/usrsctp/actions/runs/51777187847) and [CIFuzz run 51777187865](https://github.com/sctplab/usrsctp/actions/runs/51777187865). The source was checked against the live PR head, not inferred from the register's earlier branch snapshot.

#### Workflow inventory

| Workflow | Jobs and responsibilities | Actual test level / gating |
|---|---|---|
| Cross-platform CI (.github/workflows/build-with-cmake.yml) | Ubuntu 24.04 and Debian 14 Forky; macOS; Apple SDK (iOS, tvOS, watchOS); QNX 8.0; FreeBSD 15; NetBSD 10; OpenBSD 7.8; DragonFlyBSD 6; Raspberry Pi OS ARMv7 under QEMU; OpenIndiana; GNU Hurd; Windows MSVC/NMake/MinGW x86/x64; opt-in FreeBSD remote lab; CMake feature matrix; devkitPro/Switch. | One workflow currently owns build compatibility, platform smoke/regression execution, remote integration tests and static analysis. Its filename understates its scope. |
| ABI compatibility (.github/workflows/abi-compatibility.yml) | Linux x86_64; builds the fixed 0.9.5.0 baseline and candidate, compares public ABI and uploads a report. | Separate ABI gate. Run 51777187847 succeeded. |
| CIFuzz (.github/workflows/cifuzz.yml) | OSS-Fuzz image/fuzzer build validation; PR-source fuzzer smoke run; committed corpus audit; ASan partial-delivery concurrency regression; TSan receive-callback deadlock regression. | Separate fuzz/sanitizer gate. All five jobs in run 51777187865 succeeded. |

Cross-platform CI triggers on pushes to master, pull requests targeting master, and manual dispatch. The PR #782 run was a pull-request run against master. The workflow's current job conditions and the run evidence must be considered together: configured does not mean scheduled, and scheduled does not mean executed.

#### Cross-platform CI job detail

| Job | Platform/toolchain and build path | What it actually validates |
|---|---|---|
| ubuntu | Ubuntu 24.04; Autotools-only helper and Meson configure/compile. A Debian 14 Forky variant directly runs Autotools configure/build/install and pkg-config checks, Meson setup/compile, then invokes the full Unix helper. | Ubuntu Autotools and Meson are build-only in this job; no Autotools check or Meson test command is run. Debian repeats Autotools when the helper is invoked. |
| macos | macOS; Autotools-only using gmake. | Build compatibility. Runtime tests are performed by the separate macOS entries in the CMake matrix, not this job. |
| apple-sdk | macOS host; Xcode builds the usrsctp library for iOS, tvOS and watchOS. | Build-only; no SDK-target runtime tests. |
| qnx | QNX 8.0 through the QNX setup action and QEMU. | Runs only when repository variable ACCEPT_QNX_LICENSE is true. It builds with CMake and manually invokes selected regression binaries; it does not use CTest. The job did not appear in run 51777187909, so no QNX result can be claimed for that run. |
| freebsd, netbsd, openbsd, dragonflybsd | FreeBSD 15, NetBSD 10, OpenBSD 7.8 and DragonFlyBSD 6 VMs. | Each calls build-unix.sh: Autotools build, six CMake feature configurations, two smoke tests per configuration, then the regression label once on the full IPv4+IPv6+invariants configuration. |
| raspbian-arm | 32-bit Raspberry Pi OS, Cortex-A7, QEMU/arm-runner. | Calls build-unix.sh in Release mode; same six CMake configurations and smoke/regression policy. |
| openindiana, gnu-hurd | OpenIndiana 202604 build and GNU Hurd 2025 VMs. | Calls build-unix.sh; platform build compatibility plus the helper's smoke/regression selection. |
| windows | Windows 2022; MSVC CMake x86, NMake x64 and x86, MinGW CMake x64 and x86. | MSVC CMake and both MinGW CTest invocations run two loop smoke tests. NMake builds the programs and directly runs the two loop executables on each architecture. No Windows regression suite is registered by the current CMake test guards. |
| remote-lab-tests | FreeBSD 15 VM, reached from an Ubuntu-hosted job. | Runs only when SCTP_LAB_ENABLED is true. It invokes st_client once and http_client plus http_client_upcall against IPv4 and IPv6 services, with success cases and expected failures for incorrect SCTP and UDP-encapsulation ports. The job was skipped in run 51777187909. |
| build matrix | Ubuntu, macOS and Windows; 12 configurations per platform: six IPv4/IPv6 feature combinations in Debug and six in RelWithDebInfo. | 36 matrix jobs. Each runs unfiltered CTest after build/install. POSIX jobs execute the full registered set (31 tests with IPv4, 30 without); Windows jobs execute only the two smoke tests because POSIX regression registrations are excluded by NOT WIN32. |
| devkitPro | Ubuntu ARM64 runner in a pinned devkitPro container; cross-builds Switch test applications and runs them through switch2pc. | Builds 31 registered CTest applications for the IPv4-only Switch configuration. Run 51777187909 executed 31/31 successfully. This is not IPv6 coverage. |

The cross-platform workflow's Unix helper currently runs Autotools bootstrap/configure/build/distclean, then six CMake configurations. It runs the two smoke tests in each configuration and invokes ctest -L regression once for the full IPv4+IPv6+invariants configuration. It does not install the CMake build. This is why the same helper is doing build-system compatibility and runtime test orchestration.

#### Canonical CMake/CTest registration

The live programs/CMakeLists.txt registers **31 CTest cases when IPv4 is enabled** and **30 when IPv4 is disabled**, on POSIX platforms. The 31 IPv4-enabled cases break down as follows:

| Label / status | Count | Test names |
|---|---:|---|
| smoke | 2 | test_ekr_loop, test_ekr_loop_upcall |
| address | 1 | test_getaddrs (only when sctp_inet is enabled and WIN32 is false) |
| regression | 28 | test_close_race_input, test_close_race_timer, test_close_race_listen, test_reset_unordered, test_reset_multiple, test_reset_multiple_thresholds, test_recv_callback_deadlock, test_forward_tsn_callback_race, test_forward_tsn_accounting, test_iforward_tsn_accounting_r1, test_iforward_tsn_accounting_r2, test_sync_conninput_reentrancy, test_iterator_callback_dispatch, test_unaccepted_callback, test_unaccepted_callback_close_race_nothreads, test_unaccepted_callback_close_race_threaded, test_unaccepted_callback_close_child_nothreads, test_unaccepted_callback_close_unaccepted_child_nothreads, test_unaccepted_callback_close_unaccepted_child_threaded, test_unaccepted_callback_listener_close_then_child_close_nothreads, test_unaccepted_callback_listener_close_then_child_close_threaded, test_blocking_receive_abandonment_interleave_zero, test_partial_delivery_race_ordered, test_partial_delivery_race_unordered, test_partial_delivery_race_blocking, test_callback_reentrancy_getsockopt, test_callback_reentrancy_get_events, test_callback_reentrancy_assoc_down |
| registered but unlabelled | 0 | None |

The POSIX regression registrations are inside if(NOT WIN32). Native MSVC and MinGW therefore register only the two smoke tests. The test_getaddrs registration is separately guarded by sctp_inet AND NOT WIN32.

**Label defect corrected on the release-candidate branch:** `programs/CMakeLists.txt` now explicitly labels `test_reset_unordered`, `test_unaccepted_callback_close_unaccepted_child_nothreads` and `test_unaccepted_callback_close_unaccepted_child_threaded` as `regression`. The IPv4-enabled POSIX inventory is now 2 smoke + 1 address + 28 regression = 31 registered tests. The IPv6-only inventory remains 30 (the address test is absent). `ctest -L regression` should now select all 28 regression cases; this source change still needs a CI run to verify discovery and execution.

A successful Ubuntu full-feature Debug CMake matrix job in run 51777187909 executed 31/31 tests. The FreeBSD helper run executed 25/25 labelled regression tests and 2/2 smoke tests in its full feature configuration. The Switch job built and executed 31/31 registered applications. These are run results, not just source-derived expectations.

#### Program and executable classification

| Classification | Programs / tests | Actual CI treatment |
|---|---|---|| Local smoke | ekr_loop, ekr_loop_upcall | CTest smoke on POSIX and Windows CMake; directly invoked by NMake. Also included in the Switch CTest-derived manifest. |
| SCTP communication clients | st_client, http_client, http_client_upcall | Built as ordinary program targets. Invoked only by the opt-in FreeBSD remote-lab job; not part of normal always-on smoke coverage. Their server-side counterparts and the exact historical service implementation need to be resolved; see Section 3.8. |
| CTest address/API test | test_getaddrs | Registered by CMake on POSIX when IPv4 is enabled; registered in Autotools and Meson. Current CI does not invoke make check or meson test, so those registrations do not imply execution there. |
| CTest regression | The 25 labelled cases and three unlabelled cases listed above | Built and registered only on POSIX CMake configurations; all 28 are executed by unfiltered POSIX CTest, but only 25 are executed by the helper's -L regression command. |
| Built but not registered/run by current workflow | test_libmgmt, test_timer | CMake/Meson/Autotools build targets; no CTest registration or workflow invocation found. |
| Other build-only examples | chargen_server_upcall, client, client_upcall, daytime_server, daytime_server_upcall, discard_server, discard_server_upcall, echo_server, echo_server_upcall, ekr_client, ekr_peer, ekr_server, rtcweb, tsctp, tsctp_upcall | Built as program targets; no current automated test invocation found for these targets in the cross-platform workflow. |
| Switch applications | CTest-registered programs selected from generated CTest JSON | build-devkitpro.sh builds each registered CTest application into an NRO; the workflow runs the 31-entry manifest. |
| Analysis tools | Cppcheck, Clang scan-build | Run on the Ubuntu full-feature Debug CMake matrix job, not as separate workflows. In run 51777187909 both steps succeeded; scan-build reported no bugs. |

#### Build-system-specific execution

- **CMake/CTest:** canonical registration is 31 cases with IPv4, 30 without. POSIX unfiltered CTest runs all registered cases. Windows CTest runs only two smoke cases.
- **Autotools:** programs/Makefile.am declares TESTS = test_getaddrs. The current workflow runs bootstrap/configure/make (and Debian install/pkg-config checks), but does not run make check. The registered test is therefore not currently executed through Autotools CI.
- **Meson:** the live Meson definition registers test_getaddrs only. The workflow runs meson setup and meson compile, but no meson test command. The earlier assumption that Meson runs ekr_loop and ekr_loop_upcall as a smoke suite is not true for this candidate branch.
- **NMake:** programs/Makefile.nmake has no test target. The workflow builds the NMake targets and then directly executes ekr_loop.exe and ekr_loop_upcall.exe on x64 and x86.
- **MSVC CMake:** the dedicated x86 CMake path invokes unfiltered CTest, but the current CMake guards leave only the two loop smoke tests registered.
- **MinGW CMake:** x64 and x86 both invoke CTest, but the same WIN32 guard leaves only the two loop smoke tests registered. The previous register's suggestion that MinGW ran the expanded POSIX regression suite was incorrect.
- **Switch/devkitPro:** the helper enumerates all 31 registered CTest applications and builds them for Switch; the workflow ran all 31 successfully in the sampled run. The configured build is IPv4-only.
- **QNX:** the job uses a manually selected subset of regression executables and modes, not CTest discovery. It is license-gated and was absent from the sampled run.

#### Historical Buildbot mapping and remaining gaps

The dashboard evidence supplied in earlier conversations listed CPP-Check, freebsd, netbsd, openbsd, osx, Raspbian-ARM, scan-build, ubuntu, Windows CMake/NMake variants and Coverity. The dashboard also showed Buildbot version metadata (4.3.0, 2.6.0, 2.0.1, 3.10.1 and 3.6.1); the exact component/worker association for those version strings was not established.

| Historical Buildbot responsibility | Current equivalent | Migration status |
|---|---|---|
| FreeBSD, NetBSD, OpenBSD | Corresponding VM jobs in Cross-platform CI | Build and selected CTest smoke/regression coverage present. Detailed historical worker factory commands beyond the recovered FreeBSD example remain unknown. |
| macOS | macOS Autotools job plus macOS CMake matrix | Build and CTest coverage present; Apple SDK jobs add build-only targets. |
| Raspberry Pi ARM | Raspberry Pi OS ARMv7 QEMU job | Build and helper-selected smoke/regression coverage present. |
| Ubuntu | Ubuntu 24.04 CMake matrix and build-system job; Debian Forky validation | Build and full CTest matrix present; Debian currently duplicates Autotools work. |
| Windows CMake/MSVC/NMake/MinGW | CMake matrix plus explicit MSVC, NMake and MinGW paths | Builds and two smoke tests per toolchain/architecture. No expanded Windows regression suite. |
| CPP-Check | Cppcheck step in Ubuntu full-feature Debug matrix job | Present, but coupled to that matrix job rather than an independent workflow. |
| scan-build | Clang scan-build step in the same Ubuntu matrix job | Present; sampled run reported no bugs. |
| Coverity | No Coverity workflow/job found in the active candidate workflow set | Unmapped; confirm whether this historical analysis is still required or intentionally retired. |
| ekr_loop and ekr_loop_upcall | CTest smoke tests and explicit NMake runs | Present on current CI platforms where supported. |
| st_client, http_client, http_client_upcall | FreeBSD remote-lab integration job | Implemented but opt-in; skipped in run 51777187909. This is not equivalent to always-on historical execution. |

The recovered FreeBSD Buildbot build 63 (commit c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7) ran bootstrap/configure/make, CMake configure/build, ekr_loop, ekr_loop_upcall, st_client, http_client and http_client_upcall. Historical FreeBSD builds 62/63 showed st_client timeouts and http_client/http_client_upcall failures against 10.0.11.80 and 2003:a:e03:d411::80. The IPv4 endpoint is RFC 1918 private space; the IPv6 address is global-unicast space, not ULA. These historical logs establish the client invocations and target addresses, but not the server implementation or consistent success. NetBSD builds 62-64 and OpenBSD builds 62-64 showed compile failures; the exact causes were not recovered.

The historical dashboard's exact worker factories and complete command lists for NetBSD, OpenBSD, macOS, Raspberry Pi ARM, Ubuntu and Windows were not available in the source repository or recoverable from the copied output. Those details remain explicitly unknown; no FreeBSD commands have been projected onto the other workers.

#### Current inventory conclusions

1. The CI now has broad platform build coverage and meaningful POSIX regression coverage, but the coverage levels vary materially by platform and build system.
2. The helper's regression label is incomplete: three tests are silently omitted from its regression run.
3. Windows MSVC and MinGW currently provide smoke coverage only; NMake also runs the same two smoke programs. The expanded Windows regression objective is not yet achieved.
4. Autotools and Meson register test_getaddrs but the workflow does not execute those test registrations.
5. test_libmgmt and test_timer are built but not run.
6. Historical remote communication coverage exists only behind an opt-in gate and was skipped in the sampled run.
7. QNX is license-gated, uses manual test invocation rather than CTest, and has no result in the sampled run.
8. Coverity has no current equivalent. Cppcheck and scan-build are present but embedded in one CMake matrix job.
9. Debian Forky duplicates Autotools work. The cross-platform workflow mixes build-system compatibility, platform testing, static analysis and multiple architectures.
10. The PR #782 Cross-platform CI run concluded failure. The fetched job results show one macOS full-feature Debug matrix job cancelled and the remote-lab job skipped; the overall failure should not be attributed solely to that cancellation without a complete run-level failure diagnosis. The sampled Linux, FreeBSD, NetBSD, OpenBSD, Windows, Switch, ABI and CIFuzz jobs described above succeeded.

#### Inventory rules

1. Keep separate facts for executable built, test registered, test invoked, test passed and test skipped.
2. Record platform, architecture, toolchain, feature flags, CTest labels, test names and counts for each run.
3. Treat the SCTP communication clients as integration tests: prefer local in-process/loopback peers for repeatable CI, and retain the remote lab as separate interoperability coverage until its provenance and value are established.
4. Treat Cppcheck, scan-build, Coverity and fuzzers as independent quality-analysis categories, never as ordinary runtime smoke tests.
5. Record unique test names separately from repeated invocations across configurations.
6. Do not claim a test ran from a workflow definition alone. Confirm it from CTest output, a manifest or decoded job logs.
7. Keep historical unknowns explicit and do not infer worker commands from another platform's factory.

### 3.8 Integration-client/server mapping and remote-lab provenance

A source-level review of the candidate branch's client and example programs corrects the earlier assumption that all three clients simply talk to a generic external HTTP/SCTP server:

- `st_client` creates a UDP socket, registers its descriptor as an AF_CONN address, and carries SCTP packets over that UDP socket. It opens an AF_CONN SCTP association and sends an HTTP-shaped GET payload using PPID 39 (the discard PPID; the source also defines an HTTP PPID constant but does not use it in this send path).
- `ekr_server` is the in-tree AF_CONN server example. It creates/connects a UDP socket, registers it as an AF_CONN address, listens for an SCTP association, and receives/discards application data. However, its callback does not close the association when it receives application data; it closes only after the peer has already disconnected. `st_client` likewise does not close after sending: its event loop exits only after a disconnect/error callback. Therefore `ekr_server` is a transport-side match, but not a complete lifecycle match. The current remote-lab step wraps `st_client` in a 600-second timeout, and historical Buildbot output included st_client timeouts. This is a concrete likely reason a simple local pairing would hang, not evidence of a missing source file.
- `http_client` and `http_client_upcall` use ordinary IPv4/IPv6 SCTP `SOCK_STREAM` sockets with UDP encapsulation, send a GET request using HTTP/SCTP PPID 63, print received payload, and wait for the association to close. They do not validate an HTTP status or response body; successful completion depends on receiving the remote shutdown/close indication.
- `daytime_server` and `daytime_server_upcall` are closer in lifecycle to the HTTP clients: both use SCTP `SOCK_STREAM`, support UDP encapsulation, accept a connection, send one response and close the accepted socket. They are IPv4-only, listen on port 13, and send PPID 40 rather than HTTP PPID 63. Because the clients do not validate response contents or PPID, they appear suitable as a local transport/request-response/close peer after making the port configurable or passing the appropriate port. They are not an HTTP protocol server.
- `echo_server` and `echo_server_upcall` use SCTP `SOCK_SEQPACKET`, support UDP encapsulation, echo data and preserve PPID, and listen on port 7. They provide a useful IPv4/IPv6 data echo peer, but their normal server loop does not close the client association after one response. They are not drop-in replacements for the current clients without adding deliberate per-association shutdown.
- There is no evidence yet that a missing server source file must exist outside the repository. The in-tree examples cover the key transports and most message paths. The exact historical HTTP responder remains unconfirmed; it may have been a separate lab service, but that must not be assumed. A local suite can likely reuse the daytime server for IPv4 client lifecycle coverage, add a dual-stack stream responder (or adapt an existing example) for IPv6, and add a one-shot AF_CONN responder for `st_client`. Each should be proven against the existing client binaries before being promoted into CTest.

The current `remote-lab-tests` job is guarded by `vars.SCTP_LAB_ENABLED == 'true'`, runs inside a FreeBSD 15 VM hosted by an Ubuntu job, and defaults to IPv4 `10.0.11.80`, IPv6 `2003:a:e03:d411::80`, SCTP port 80 and UDP-encapsulation port 9899. The IPv4 default is private RFC 1918 space. The IPv6 default is global-unicast space, not a private ULA. All are overrideable repository variables. The job is not present in the upstream `sctplab/usrsctp` master version of `build-with-cmake.yml`; it is a fork/RC workflow addition. Its exact introducing commit and the original owner/purpose of the remote lab have not yet been traced. The historical Buildbot run shows that the clients were used before the current opt-in workflow, but does not establish that the current job inherited the same server host or configuration.

**Decision direction:** first reproduce the client/server interactions locally using in-tree examples or minimal adaptations, preserving distinct coverage for AF_CONN-over-UDP and IP-SCTP-over-UDP-encapsulation. Once proven, register them as CTest integration tests and run them on the same broad set of platforms that supports smoke/regression execution. Keep the external lab as an additional opt-in interoperability check until local parity is demonstrated; do not remove it or claim it is redundant before the server behaviour and historical purpose are understood.


### 3.9 Integration-test investigation and sequencing

Integration implementation was initially deferred until after the core build, smoke and regression workflow split. The user subsequently explicitly asked to proceed with integration while core platform verification continued. The current source analysis and implementation are recorded in Sections 3.11-3.12.

Current evidence and conclusions:

- Historical Buildbot FreeBSD build 63 invoked `st_client`, `http_client` and `http_client_upcall`, in addition to `ekr_loop` and `ekr_loop_upcall`. The recovered evidence establishes these invocations, not a complete successful test history or the full remote server implementation.
- `st_client` uses AF_CONN over UDP. In-tree `ekr_server` is a transport-side listener, but it does not reply or close on receipt of application data. It is not a drop-in peer for the client's expected shutdown.
- `http_client` and `http_client_upcall` use IP SCTP with UDP encapsulation and wait for response data followed by peer closure. The daytime servers are closer lifecycle matches, but are IPv4-only and use daytime PPID/data; the echo servers keep the association open. None is an exact HTTP/SCTP server.
- The opt-in `remote-lab-tests` job was present in the fork implementation base and not in the inspected upstream master workflow. It runs clients against external endpoints and does not start a local server or configure a VPN.
- `10.0.11.80` is private IPv4; `2003:a:e03:d411::80` is global-unicast IPv6. The workflow contains no private-network route setup, so the private endpoint is not inherently reachable from a standard GitHub-hosted runner.
- A local loopback peer has now been implemented for AF_CONN/UDP and IP UDP-encapsulated SCTP over IPv4/IPv6. The new CTest integration test runs the existing clients against it; the opt-in remote lab remains a separate external interoperability check.
- The initial five-scenario prototype passed on Ubuntu 24.04 and Debian Forky; that run predates the addition of wrong-port cases. The expanded thirteen-scenario suite passed on FreeBSD 15 and NetBSD 10 in run 52146414738 (one CTest case per platform; approximately 175s and 168s respectively). Other platform jobs are still running/queued. Cross-platform validation is ongoing; Switch is excluded from the process-based harness, while QNX should execute it through its CTest action when QNX is enabled and provisioned.

**Current sequencing:** integration implementation is now in progress at the user's direction. Continue validating the core workflows in parallel; do not claim Buildbot parity until the remote server-side details are recovered or the local scenarios are shown to cover the relevant behaviour. The target is broad platform execution subject to demonstrated OS/runtime capability.


### 3.10 Task 2 implementation baseline: Windows CTest branch

Task 2 is being implemented on `ci/separate-build-test-workflows`, created from `feature/windows-ctest-coverage` at PR #63 head `4b870ce1393331a450b0c74c3554ca5a2ac108e0`. This branch, not the earlier PR #782 snapshot in Section 3.7, is the implementation baseline.

Reconciliation against its live files found material differences from the earlier inventory:

- `programs/CMakeLists.txt` now registers `test_libmgmt` and `test_timer` with the regression label, in addition to the expanded reset, callback, reentrancy and race tests. The exact count must be generated from CTest on the target branch during implementation; do not reuse the earlier 31/30 count.
- The Windows CMake guards have been expanded: portable AF_CONN tests are built on Windows, and the pthread-dependent regression targets are enabled for MinGW via winpthreads while remaining excluded from native MSVC. MinGW now runs a six-configuration feature matrix and the regression label on the full IPv4+IPv6+invariants configuration. This is materially broader than the PR #782 baseline's two-test MinGW smoke coverage.
- NMake x64 and x86 now invoke the `test` target in addition to building the programs. Preserve its exact test inventory.
- The Switch helper derives its test manifest from CTest and the current workflow runs two configurations: IPv4+invariants with all registered tests, and IPv4 standard with smoke tests. The workflow currently expects 35 total Switch invocations. Preserve both invocations and their manifest/runner behaviour.
- Meson currently registers `test_getaddrs` plus `ekr_loop` and `ekr_loop_upcall` in the `smoke` suite (the loop tests are marked non-parallel). The workflow invokes `meson test --suite smoke` on Ubuntu and Debian. This corrects the older register statement that Meson only registered `test_getaddrs` and did not run tests; that statement applies to the older PR #782 snapshot, not this implementation base.
- `.github/scripts/build-unix.sh` still combines Autotools bootstrap/configure/build/distclean with six CMake feature configurations, smoke tests in all six, and regression tests in the full IPv4+IPv6+invariants configuration. Debian Forky runs Autotools and Meson directly, then calls the helper, duplicating Autotools. This is the primary Task 2 separation target.
- The current .github/workflows/build-with-cmake.yml contains Apple SDK, QNX (temporarily disabled pending the persistent cache), BSD, ARMv7, OpenIndiana, GNU Hurd, Windows and Switch platform paths, plus the 96-job upstream-aligned Ubuntu/macOS/Windows CMake build/install matrix. The external lab execution is not part of the current integration design. Cppcheck and scan-build are embedded in the full-feature Ubuntu matrix job. Keep the remote-lab job unchanged and defer its replacement/design to the final integration task.

These branch-specific facts supersede conflicting older workflow/test-count claims in Section 3.7 when implementing Task 2. The historical inventory remains useful for explaining what the earlier RC branch did, but Task 2 must preserve the richer Windows CTest branch behaviour.



### 3.11 Task 2 implementation state on `ci/separate-build-test-workflows`

The implementation branch is based on `feature/windows-ctest-coverage` at PR #63 head `4b870ce1393331a450b0c74c3554ca5a2ac108e0`. The following reflects the current implementation, not the earlier PR #782 snapshot.

**Workflow ownership and preservation**

| File | Current responsibility and preservation notes |
|---|---|
| `.github/workflows/build-with-cmake.yml` | Retains its original filename and CMake build responsibilities: platform jobs, Apple SDK cross-builds, the 96-job upstream-aligned Ubuntu/macOS/Windows build/install matrix, temporarily disabled QNX, and devkitPro/Switch. QNX remains disabled pending the persistent cache. Switch remains here by explicit decision and uses the separate artifact-backed CTest application execution job. |
| `.github/workflows/build-autotools.yml` | Autotools bootstrap/configure/build across the same ten Unix-like platform targets represented by the base branch: Ubuntu, Debian Forky, macOS, FreeBSD, NetBSD, OpenBSD, DragonFlyBSD, Raspberry Pi OS ARMv7, OpenIndiana and GNU Hurd. Debian retains install and pkg-config validation. No `make check` was present in the base workflow, and none has been invented. |
| `.github/workflows/build-meson.yml` | Meson is build-only by explicit user decision. The current build matrix includes Ubuntu, Debian Forky, macOS and FreeBSD. It does not run meson test; do not restore Meson runtime testing. Upstream sctplab/usrsctp master has no Meson workflow; this remains fork-specific build compatibility. |
| `.github/workflows/test-cmake.yml` | Builds test binaries in the same job that runs them. Preserves six-feature-configuration smoke coverage and runs the full regression label in the canonical IPv4+IPv6+invariants configuration. Retains Windows MSVC x64 smoke coverage, MSVC x86 smoke, NMake x86/x64 `test` targets, and MinGW x86/x64 smoke plus full-feature regression. NMake's `test` target runs `ekr_loop.exe` and `ekr_loop_upcall.exe`; these remain two smoke tests per architecture. Switch is deliberately not moved here. |
| `.github/workflows/test-integration.yml` | New local loopback integration workflow. Builds and runs the existing clients against an in-tree test peer on Ubuntu, Debian, macOS, FreeBSD, NetBSD, OpenBSD, DragonFlyBSD, Raspberry Pi ARMv7, OpenIndiana, GNU Hurd, and Windows MSVC/MinGW x86/x64. Also contains the preserved opt-in external lab job. QNX's existing CTest action should run the integration registration when its QNX job is able to execute; Switch is excluded from the process-based local harness. |
| `.github/workflows/abi-check.yml` | Uses libabigail `abidiff` against the fixed 0.9.5.0 baseline, matching baseline/candidate shared-library builds, installed public headers, an uploaded text report and explicit suppressions for identified internal ELF symbols. This intentionally replaces the base branch's `abi-dumper`/`abi-compliance-checker` flow and HTML compatibility report to match libtorrent's `abidiff` approach. The libtorrent RC_2_1 repository also has `.github/abi-suppressions.txt`; usrsctp now has its own file. |
| .github/workflows/cppcheck.yml | Uses six direct-source Cppcheck models: unix64, unix32, win32A, win32W, win64 and mips32. The Windows models use actual MinGW-w64 compiler predefined macros and compiler-reported include paths; native models use their platform headers and the Cppcheck compatibility header. No CMake compilation database is generated or consumed. These are analysis data models, not six runtime test suites. |
| `.github/workflows/scan-build.yml` | Independent Clang static-analysis workflow. The earlier invocation was not valid evidence: CMake selected its compiler before scan-build wrapped only the later build, and the log contained no analysis reports. The corrected invocation wraps configure and build together. Runs 52144322580 and 52146414718 both confirm compiler interception and generate HTML reports with the same 14 findings: 7 null dereferences, 2 memory leaks, 4 use-after-free reports and 1 dead nested assignment. The workflow correctly fails under `--status-bugs`; findings require source-level triage. All 14 findings are in source files unchanged from `feature/windows-ctest-coverage`, so this refactor exposed pre-existing analyzer findings rather than introducing them. Initial review suggests several analyzer-model false positives around TAILQ removal/reassignment, saved mbuf-next pointers, route-cache ownership and internal non-null/out-parameter invariants; the callback null-data path and `test_getaddrs` count assertion merit defensive review. No findings have been suppressed or source changes made. Exact historical Buildbot flags have not been recovered. |
| `.github/workflows/cifuzz.yml` | Existing five fuzz jobs retained and made eligible on the implementation branch. A completed run 52127703498 passed all five jobs; the newer run after later workflow changes still needs a final result. |

**Helper scripts**

- `.github/scripts/build-autotools.sh` contains only Autotools bootstrap/configure/build. It replaces that portion of the former combined helper and is called by the ten Autotools platform jobs.
- `.github/scripts/cmake-feature-matrix.sh` owns the six CMake feature configurations. `build` configures/builds them; `test` adds smoke tests in all six and regression once in the full-feature configuration; `integration` configures/builds only the full-feature configuration and runs the CTest integration label.
- `.github/scripts/build-devkitpro.sh` marks its cross-build with `SCTP_SWITCH=ON`, so process-based integration helpers are not built or registered on Switch.
- The former `.github/scripts/build-unix.sh` has been deleted after its responsibilities were split. It was no longer referenced by any workflow. Its Autotools sequence, six CMake builds, smoke runs and canonical regression run are represented by the two new helpers and their owning workflows. The old `make distclean` was only needed because Autotools and CMake ran sequentially in one job; they now run in separate clean jobs.

**CTest inventory and intentional coverage policy**

- Before the new integration registration, this implementation branch had 33 CTest registrations with IPv4 enabled (2 smoke and 31 regression) and 32 with IPv4 disabled (2 smoke and 30 regression).
- `test_getaddrs` is regression-labelled, so it is included in the canonical regression run.
- The new local integration test adds one CTest registration only when both IPv4 and IPv6 are enabled and `SCTP_SWITCH` is not set. The full-feature native configuration therefore has 34 registrations: 2 smoke, 31 regression and 1 integration. IPv4-disabled configurations do not register the integration test.
- Switch remains at its existing 35 CTest-derived application invocations across its two configurations.
- The original native 36-job CMake matrix ran unfiltered CTest across 12 configurations per platform: six IPv4/IPv6/invariants combinations in both Debug and RelWithDebInfo. The current test-cmake Unix/macOS jobs run smoke across the six Debug feature combinations and regression once in full-feature Debug. Thus the RelWithDebInfo CTest execution on Ubuntu/macOS is currently absent, in addition to reducing repeated regression runs across feature variants. The native build workflow still builds all 36 combinations; Windows MSVC x64 still runs smoke across all 12. This is a real runtime-coverage reduction, not a missing test registration. User decision is required on whether to restore a representative RelWithDebInfo CTest run (at minimum smoke, potentially full-feature regression) on Ubuntu/macOS.

**Previously completed verification snapshot (not the final branch-head run)**

- CMake build run 52127703846: all non-cancelled build/platform jobs succeeded, but macOS and Apple SDK jobs were cancelled; QNX was skipped because it was hard-disabled at that point. Overall run was not green.
- CMake test run 52127703821: 12 jobs succeeded and macOS was cancelled. Overall run was not green.
- Autotools run 52127703520: nine jobs succeeded and macOS was cancelled. Overall run was not green.
- Meson run 52127703513: Ubuntu and Debian both passed; logs confirm 2/2 smoke tests on each.
- ABI run 52127703579 passed the incompatibility gate, but a later report inspection showed this wording was too strong: it contained two compatible public API additions and one changed internal variable. The subsequent run 52144322567 confirmed the same result. The internal variable was `system_base_info`, not `sctp_base_info`; the suppression file was corrected to `system_base_info`. Corrected run 52145282194 passed with 0 removed, 0 changed, 2 added functions and 0 variable changes. The additions are the two public `usrsctp_sysctl_*_ootb_with_zero_cksum` APIs; no incompatible ABI change was detected.
- CIFuzz run 52127703498: 5/5 jobs passed.
- The old single-model Cppcheck run and the old scan-build run are not sufficient evidence for the new matrix/analyzer setup. The scan-build run in particular had no reports and must not be described as a successful analysis.
- Newer branch-head runs are listed in Section 7. Treat queued, cancelled and skipped jobs as unverified.

### 3.12 Integration-test source analysis and local reproduction

**Historical evidence**

Historical Buildbot FreeBSD build 63 invoked `ekr_loop`, `ekr_loop_upcall`, `st_client`, `http_client` and `http_client_upcall`. The recovered evidence confirms those client/test invocations; it does not establish the complete remote server implementation or exact command arguments used by every historical Buildbot run.

**In-tree server comparison**

- `st_client` sends SCTP over a connected UDP socket using AF_CONN, sends its payload with PPID 39, and waits for the peer to close. `ekr_server` is an AF_CONN/UDP listener, but its receive callback logs data and does not reply or close on receipt. It is not a drop-in peer for the client's expected shutdown.
- `http_client` and `http_client_upcall` use IP SCTP with UDP encapsulation and wait for response data followed by peer closure. `daytime_server` and `daytime_server_upcall` are closer IPv4 request/response/close examples, but bind AF_INET, use the daytime PPID (40), and return daytime data rather than HTTP. `echo_server` supports IPv6 and UDP encapsulation but echoes and keeps the association open. There is no dedicated in-tree HTTP/SCTP server or one-shot AF_CONN responder matching the historical clients exactly.
- Therefore the historical Buildbot clients could have used a pre-deployed remote endpoint/service. That is a normal integration-test arrangement and does not require server source to be in the same repository. The exact server-side source/configuration remains unknown.

**Remote-lab job provenance and reachability**

- The opt-in `remote-lab-tests` job was already present in the fork's `feature/windows-ctest-coverage` implementation base and was not present in the upstream `sctplab/usrsctp:master` CMake workflow. Its exact introducing commit/provenance has not yet been recovered.
- The job runs clients against external endpoints; it does not start an in-repository server and does not configure a VPN/tunnel.
- `10.0.11.80` is an RFC1918 private IPv4 address. `2003:a:e03:d411::80` is global-unicast IPv6, not a private IPv6 address. A standard GitHub-hosted runner has no implied route to the private IPv4 endpoint. The job remains opt-in through `SCTP_LAB_ENABLED` and is not a substitute for a reproducible local suite.

**Local test implementation**

- Added `programs/test_integration_server.c`, a test peer with AF_CONN-over-UDP and IP SCTP UDP-encapsulation modes for IPv4 and IPv6. It responds and closes the association.
- Added `programs/test_integration_runner.c`, a cross-platform process harness that starts the peer, runs the existing client executable and checks both processes exit successfully.
- Registered one CTest case, `test_integration_clients`, with the `integration` label when IPv4 and IPv6 are enabled and the build is not marked `SCTP_SWITCH`. It covers thirteen scenarios: `st_client` over AF_CONN/UDP; for each of `http_client` and `http_client_upcall`, IPv4 and IPv6 success, wrong SCTP port and wrong UDP-encapsulation port cases. The negative cases require the same expected client exit codes (60 or 61) as the external lab matrix.
- The local HTTP peer returns a valid HTTP response using PPID 63, but this is a transport/lifecycle test rather than a full HTTP application conformance test: the existing clients do not validate the response body or HTTP semantics, and the server does not enforce the incoming request PPID. The expanded runner also checks the existing clients' expected 60/61 exit codes for incorrect SCTP and UDP encapsulation ports.
- The local integration suite is run by `test-integration.yml` on native CMake platforms and Windows MSVC/MinGW x86/x64. QNX should include it through its CTest action. Switch is excluded because the process harness cannot spawn peer applications from an NRO; its existing CTest-derived Switch tests remain in `build-with-cmake.yml`.
- Initial run 52142661637: Ubuntu 24.04 and Debian Forky passed the first five-scenario prototype (one CTest case each) in approximately 8-9 seconds. The runner has since been expanded to thirteen scenarios to include wrong SCTP and UDP-encapsulation ports; that expanded run is pending. The opt-in external lab job was skipped because its gate was not enabled.

## 4. Target architecture

The separation is by responsibility, not by operating system alone. Platform-specific jobs remain explicit, while build compatibility, CTest runtime testing, static analysis, ABI checking and integration testing have independent ownership.

### 4.1 Workflow ownership

| Workflow | Primary responsibility | Contents and boundaries |
|---|---|---|
| `.github/workflows/build-with-cmake.yml` | CMake build compatibility | Retain the filename. The platform jobs build on Debian, BSDs, Raspberry Pi ARMv7, OpenIndiana, GNU Hurd and Windows. The Apple SDK section cross-builds iOS/tvOS/watchOS and is build-only. The 96-job matrix covers Ubuntu/macOS/Windows across both build types and all four independent boolean CMake options (sctp_debug, sctp_invariants, sctp_inet, sctp_inet6), and runs the CMake install target for every combination. QNX and devkitPro/Switch remain here as explicitly requested: QNX builds and runs CTest through its QEMU action; Switch cross-builds and executes the CTest-derived manifest through the `switch2pc` adapter. |
| `.github/workflows/build-autotools.yml` | Autotools compatibility | Bootstrap/configure/build on the ten Unix-like platforms listed in Section 3.11. Debian also installs and validates pkg-config metadata. No `make check` is added. |
| `.github/workflows/build-meson.yml` | Meson compatibility and its existing smoke suite | Meson runs on Ubuntu and Debian Forky, matching the fork base branch. It configures/compiles and runs the two-test `smoke` suite. Upstream `sctplab/usrsctp:master` does not currently have a Meson workflow. |
| `.github/workflows/test-cmake.yml` | Native CTest smoke/regression testing | Builds binaries in the same job that runs them. Smoke runs across the six feature configurations; the regression label runs in the canonical full-feature configuration. Preserves MSVC, NMake and MinGW paths. Switch remains in `build-with-cmake.yml`. |
| `.github/workflows/test-integration.yml` | Local and optional external SCTP integration testing | Runs the local server/client harness across supported native CMake platforms and Windows MSVC/MinGW. Retains the external lab job as a separately gated, non-local test. |
| `.github/workflows/abi-check.yml` | ABI compatibility | Uses libabigail `abidiff` against the fixed 0.9.5.0 baseline, public installed headers and reviewed internal-symbol suppressions. This intentionally replaces the base branch's `abi-dumper`/`abi-compliance-checker` HTML report. || `.github/workflows/cppcheck.yml` | Cppcheck static analysis | Runs the six OS/architecture data models listed in Section 3.11. The `unix64` model retains the original compile-database scan; the additional models are direct source scans. A project suppression file is used only for reviewed analyzer limitations in the additional models. These are analysis models, not cross-compiled builds. |
| `.github/workflows/scan-build.yml` | Clang static analysis | Runs scan-build with compiler interception established during CMake configuration and build; uploads logs/reports. |
| `.github/workflows/cifuzz.yml` | Fuzzing quality gate | Retains the five existing OSS-Fuzz/CIFuzz/ASan/TSan jobs. |

The CMake workflow's three major sections have distinct purposes: platform jobs exercise CMake on operating systems that are not represented by the default runners; Apple SDK jobs cross-compile against Apple platform SDKs without claiming runtime tests; and the matrix job exercises the native compiler/build-type/feature-option combinations. The Switch job is a separate CMake cross-toolchain plus execution adapter, not another native matrix entry.

### 4.2 Scripts and helper ownership

- `.github/scripts/build-autotools.sh` owns Autotools bootstrap/configure/build only.
- `.github/scripts/cmake-feature-matrix.sh` owns CMake feature-matrix modes: `build`, `test` and `integration`.
- `.github/scripts/build-devkitpro.sh` owns Switch cross-build/CTest-manifest execution and marks the build with `SCTP_SWITCH=ON`.
- The former combined `.github/scripts/build-unix.sh` was removed once no workflow referenced it. Its work is now split between the Autotools and CMake helpers; the separate clean jobs no longer need the old Autotools `distclean` between build systems.
- Keep platform-specific commands explicit. Add reusable actions only when a repeated stable sequence justifies them.

### 4.3 Test taxonomy

1. **Build-only:** configure/build/install succeeds. No runtime claim.
2. **Smoke:** quick runtime check suitable for broad platform coverage. Existing examples include `ekr_loop` and `ekr_loop_upcall`.
3. **Regression:** expanded CTest suite covering deeper API/protocol behaviours, including reset, callback, reentrancy and race cases.
4. **Integration:** multi-process SCTP client/server communication over AF_CONN/UDP and IP UDP encapsulation, with local and separately gated external scenarios.
5. **Platform-specific:** tests requiring an SDK, OS behaviour, cross-toolchain, network setup or hardware/runtime adaptation.

Keep discovery, execution, skip and failure counts separate. A test being built or registered does not prove it ran.

### 4.4 Coverage strategy

- Keep broad CMake build compatibility separate from runtime tests.
- Run smoke across the six established Debug feature configurations.
- Run the full regression label in the canonical IPv4+IPv6+invariants Debug configuration.
- Resolve whether Unix/macOS should also run RelWithDebInfo smoke and/or a full-feature regression pass; the base native matrix did run CTest in that build type.
- Run local integration tests in a separate CTest label and workflow so they do not inflate smoke/regression counts.
- Keep QNX and Switch in the existing CMake workflow; use CTest-driven execution where possible and document platform-specific adaptations.
- Do not claim universal integration support until the per-platform runs have passed. Switch is currently excluded from the process-based local integration harness.

### 4.5 Relationship to libtorrent CI

Libtorrent RC_2_1 provides useful patterns for independent ABI, Cppcheck and fuzz workflows. Its Cppcheck platform models and libabigail suppression-file approach have been adapted to usrsctp. Do not copy its workflow structure blindly: its primary build-system mix differs from usrsctp's Autotools/CMake/Meson/CTest and historical Buildbot requirements.

---


## 5. Numbered delivery tasks and definitions of done

Statuses use **Not started**, **In progress**, **Blocked**, or **Done**. A task is Done only when every DoD item is satisfied and evidence is recorded below. Subtasks can be tracked in the task's evidence section or in follow-up commits/PRs.

### 1. Establish and maintain the authoritative CI inventory

**Outcome:** A maintained, evidence-backed inventory of every CI workflow/job and every program/test relevant to build, smoke, regression, historical communication and static-analysis coverage.

**Why:** The same executable can be built by several build systems but run by only one, while other programs are registered only in CTest or depend on a remote SCTP service. Without recording those distinctions, a workflow can look comprehensive while silently omitting historical behaviour or repeating tests unnecessarily.

**Definition of done**
- [x] Every workflow and job on the active release-candidate development branch is listed with OS/architecture/toolchain, build system, feature flags, build/install steps, test command, test level and gating conditions.
- [x] Every program target is classified as build-only example, local smoke test, regression test, remote integration test or analysis tool.
- [x] The CMake/CTest inventory lists every registered test name, its label, platform/build guards, and conditional registration (including the IPv4-only `test_getaddrs` case).
- [x] Autotools, Meson, NMake, MinGW, MSVC, Switch and QNX test registration/execution are recorded separately; no cross-build-system coverage is inferred.
- [x] Historical Buildbot `st_client`, `http_client`, `http_client_upcall`, `ekr_loop`, `ekr_loop_upcall`, Cppcheck and scan-build responsibilities are mapped to current equivalents or explicitly marked as gaps.
- [x] Remote endpoint dependencies, opt-in conditions, expected-failure cases and address-family coverage are documented.
- [x] Duplicate builds/tests, parallelism/resource conflicts, inconsistent names and build-only versus runtime-test confusion are identified.
- [x] Configured intent is distinguished from actual discovery, execution, pass, skip and failure evidence.
- [x] The inventory is checked against live workflow/source files and representative successful run logs; unknown historical details remain explicitly unknown.

**Final status:** Done (live candidate workflows, build/test registrations, representative job logs and historical Buildbot evidence reconciled in Section 3.7; unavailable historical worker factories are explicitly marked unknown).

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

**Current status:** In progress. Build-system workflows, CTest separation, static-analysis/ABI workflows and the local integration harness are implemented. Latest branch-head evidence is recorded in Section 7; Cppcheck, scan-build and integration failures remain open, as do the Switch build/test split and platform gaps.

### 3. Preserve and clarify the upstream-style CMake compatibility matrix

**Outcome:** Broad CMake configure/build/install coverage remains independently visible.

**Why:** Upstream master uses a 96-configuration CMake matrix as build-compatibility coverage. The RC's added runtime testing should complement, not accidentally replace or narrow, that purpose.

**Definition of done**
- [ ] The intended OS, build-type and feature-option matrix is documented.
- [ ] All supported matrix combinations configure, build and install, or have a documented platform-specific exclusion.
- [ ] Build-only jobs do not imply runtime-test coverage.
- [ ] Matrix changes are justified by compatibility evidence and release needs.
- [ ] Workflow output identifies the effective feature configuration.

**Current status:** In progress. The CMake build workflow and CTest workflow are separated; branch-head platform validation remains open.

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

**Current status:** In progress. The standalone Autotools helper and workflow are implemented; branch-head platform validation remains open.

### 5. Define Meson as a build-system compatibility path with deterministic smoke execution

**Outcome:** Meson configure/build and the base-branch registered smoke suite run consistently without misleading coverage claims.

**Why:** Meson is a portability/cross-compilation build-system option, not the project's expanded regression framework. The fork base runs the two loop examples in the `smoke` suite; the workflow now preserves that execution.

**Definition of done**
- [ ] Meson configure/build coverage is explicit for each selected platform.
- [ ] The workflow states which Meson tests are in the `smoke` suite and which are not.
- [ ] Tests sharing UDP ports are serialised or otherwise isolated.
- [ ] The decision whether `test_getaddrs` belongs in Meson smoke is documented and reflected in execution.
- [ ] Meson smoke results are not reported as execution of the expanded CTest regression suite.
- [ ] Debian/Ubuntu/macOS Meson paths do not cause duplicate unrelated builds.

**Current status:** In progress. Meson smoke was restored on Ubuntu and Debian Forky; branch-head Actions validation remains open.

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

**Current status:** In progress. The local client/server harness is implemented; historical remote server-side configuration and other worker factories remain unknown.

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

**Current status:** In progress. Regression labels and an integration label are implemented; cross-platform discovery/execution counts remain to be verified.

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

**Current status:** In progress. NMake and Meson smoke paths are preserved; broad platform test runs remain to be verified.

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

**Current status:** In progress. The 31-test regression label runs in the canonical full-feature configuration; branch-head platform counts remain to be verified.

### 10. Complete Windows coverage by toolchain, without conflating the levels

**Outcome:** Explicit and verified Windows coverage for MinGW, MSVC and NMake according to each toolchain's capabilities.

**Why:** These are distinct build environments with different compatibility and runtime constraints. A passing MinGW regression run does not prove MSVC or NMake ran the same suite.

**Definition of done**- [ ] MinGW test discovery and execution are inventoried, with a documented path to the broad regression suite (target approximately 43 tests where supported).
- [ ] Required Windows compatibility headers/helpers are reviewed for correct ownership and reuse; do not move code into `platform_helpers.h` merely for superficial consolidation.
- [ ] MSVC's current two-test smoke scope is explicit and either retained with rationale or expanded based on demonstrated compatibility.
- [ ] NMake build and its two smoke tests are separately reported.
- [ ] IPv4/IPv6 feature combinations are recorded for each toolchain.
- [ ] Each Windows job reports exact discovered/executed/skipped tests.
- [ ] No toolchain's coverage is inferred from another toolchain's result.

**Current status:** In progress. MSVC, NMake and MinGW smoke/regression ownership is preserved; integration harness now covers MSVC and MinGW x86/x64.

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

**Current status:** In progress. Switch remains in the CMake build workflow and its CTest-derived adapter passed 35 invocations in run 52147506072. Build and test are still combined. The generic process-based integration target is excluded by `NOT SCTP_SWITCH`; a host-server/NRO-client adapter remains to be implemented.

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

**Current status:** In progress. The hard disable is removed. QNX 8.0/QEMU ran successfully in run 52147506072: CTest discovered 34 tests and the action reported 34 passed, 0 failed. This included `test_integration_clients` as test 34. The result proves the current IPv4+IPv6 Debug/invariants configuration works in this run; repeatability and any alternate configurations remain to be checked.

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

**Current status:** In progress (the workflow now uses `abidiff` against fixed tag 0.9.5.0 with matching CMake shared-library builds; final Actions verification and review of the report are pending).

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

**Current status:** In progress. Cppcheck and scan-build are separate workflows. Latest run 52147506113 passed unix64, unix32 and mips32 but failed win32A, win32W and win64 on Cppcheck internal AST errors and Windows-model format diagnostics. Latest scan-build run 52147506049 intercepted compilation and generated a 14-finding report; `--status-bugs` correctly failed the gate. Findings need triage.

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
| D-04 | Keep Meson build-only; do not run Meson tests. | Meson setup/compile is retained as build-system compatibility; the user deliberately removed Meson test execution. Upstream master has no Meson workflow. | Agreed; tests intentionally excluded |
| D-05 | Run broad smoke tests and selective full regression tests. | Avoid duplicate suite execution across every feature combination while retaining broad runtime coverage. | Agreed |
| D-06 | Preserve historical Buildbot communication coverage in the migration. | Detailed FreeBSD builder ran loop and client/server communication examples; Buildbot was not build-only. | Agreed |
| D-07 | Keep Switch/devkitPro as a platform-specific path. | Its cross-toolchain and runtime constraints differ from native desktop platforms. | Agreed |
| D-08 | Initially pause QNX while the CTest and IPv4/IPv6 path is resolved; re-enable it for a controlled validation run once the workflow is corrected. | The job is no longer hard-disabled and now passes its CTest plan through the QNX action. Actual execution still requires credentials and explicit license acceptance. | Superseded by D-20 |
| D-09 | Do not restore Meson smoke execution. | Although the base branch ran two Meson smoke examples, the user explicitly removed this execution in the current design. | Superseded by D-04 |
| D-10 | Use libtorrent CI as a source of patterns, not a template to copy. | Independent ABI/static/fuzz workflows and reusable actions are useful; its build/test ownership differs. | Agreed |
| D-11 | Keep executable targets, registered tests, workflow invocations and passed test results as separate inventory facts. | Live CMake, Meson, Autotools and NMake files demonstrate that programs can be built without being registered or run; remote tests also depend on opt-in external services. | Agreed |
| D-12 | Use the live PR #782 source and Actions logs as the authoritative Task 1 baseline; correct the earlier 33-test/MinGW/Meson/Switch assumptions. | Candidate head de062d2 and run 51777187909 show 31 CTest registrations with IPv4, 25 regression labels, three unlabelled tests, Windows smoke-only registration, Meson build-only execution and a 31/31 Switch run. | Recorded |
| D-13 | Label all registered POSIX regression cases consistently and investigate local peers for historical SCTP clients. | The three former unlabelled cases now carry the regression label. `ekr_server` does not reply/close as `st_client` expects; daytime servers are IPv4-only and use daytime PPID, while echo_server keeps the association open. The new local peer covers the missing response/close behaviour. | Implemented |
| D-14 | Originally defer integration implementation until core workflows were separated; then begin it when explicitly requested. | The user asked to proceed with integration after the workflow split was implemented, while continuing core validation. Historical Buildbot server-side details remain partly unknown; the local harness is an evidence-based reproduction, not a claim of exact remote-service parity. | Superseded; integration implementation in progress |
| D-15 | Keep build-system compatibility and runtime CTest ownership separate, while retaining Switch in the existing CMake workflow. | Switch build and execution are separate artifact-backed jobs. QNX build and test passed 34/34 in the controlled validation, then were disabled pending a persistent external cache. | Implemented; QNX temporarily disabled |
| D-16 | Build CTest binaries in the same job that executes them; keep runtime tests separate from build compatibility. | Avoid artifact coupling. The main 96-job CMake build/install matrix mirrors upstream; runtime tests are separately owned by test-cmake.yml and test-integration.yml. | Implemented in workflow design; execution verification pending |
| D-17 | Recreate the historical SCTP client communication paths with a local loopback server/client harness and a distinct integration label. | In-tree examples do not exactly match the clients' response/close behaviour. The new test peer supplies AF_CONN/UDP and IP UDP-encapsulation peers. The former external lab job was removed; no upstream-master provenance was found. | Implemented; cross-platform verification pending |
| D-18 | Use the libtorrent-style six-model Cppcheck matrix, adapted to usrsctp, without compilation databases. | All six models use direct source analysis; Windows models obtain macros and header search paths from real MinGW-w64 compilers. | Implemented; matrix verification pending |
| D-19 | Keep the CI register only on ci-register, not on implementation branches. | The working copy was consolidated into this branch and deleted from the implementation branch. | Done |
| D-20 | Validate QNX CMake build and CTest, then disable its jobs until a persistent cache is available. | QNX 8.0/QEMU completed the build and all 34 CTest cases successfully. Both QNX-specific jobs are now guarded with `if: false` while the R2 cache plan is deferred. | Validated 34/34; temporarily disabled |
| D-21 | Require evidence that scan-build actually intercepted compilation before reporting a clean analysis. | The previous successful job produced no reports and did not establish compiler interception. The new workflow wraps CMake configure and build together, captures verbose output and uploads its report. | Corrected; run pending |
| D-22 | Keep NMake and Meson build-only. | NMake x86/x64 compile the library and programs but do not run smoke tests. Meson configures and compiles on its selected platforms but does not run Meson tests. Both runtime-test removals are deliberate. | Agreed; build-only |
| D-23 | Keep the register canonical on ci-register. | Implementation branches should contain code/workflow changes only; progress and design history belongs in this register branch. | Done |

## 7. Progress and evidence ledger

Update this section as work lands. Prefer commit and workflow-run links over prose claims.

| Date | Item | Evidence | Result / follow-up |
|---|---|---|---|
|---|---|---|---|
| 2026-12-26 | CI architecture and current-state inventory discussion | This register; upstream baseline `c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7` | Initial design consolidated; validate against current RC branch before implementation. |
| 2026-12-26 | QNX job paused and Meson loop tests serialised on RC work branch | Commit [ad9fe3f](https://github.com/jasminsehic/usrsctp/commit/ad9fe3f9b109e38e04fe98729a6a88efe013525f); [Actions run 51945468990](https://github.com/jasminsehic/usrsctp/actions/runs/51945468990) | Run was pending at last check; confirm final status. Changes are not part of this register branch unless separately merged/cherry-picked. |
| 2026-12-26 | Register branch created from fork master | `ci-register` | This document is the first register entry. |
| 2026-12-26 | PR #63 consolidated to one commit | [`54fd29d`](https://github.com/jasminsehic/usrsctp/commit/54fd29d13a39db1f2dc850c191be898d74b3ae75) | Replaced the 41-commit PR head with one commit containing the identical final tree and the original PR base as its parent. PR remains open; new CI development can proceed as additional commits. |
| 2026-12-26 | Added source-derived program/test inventory | [PR #63 branch](https://github.com/jasminsehic/usrsctp/tree/feature/windows-ctest-coverage); Section 3.7 | Initial inventory recorded; later live reconciliation corrected the test count and platform execution claims. |
| 2026-12-27 | Deferred integration-test implementation to the final workflow stage | Section 3.9 and Decision D-14 | Current source findings, server-example mismatches, address classification, unknown remote-lab provenance and the agreed sequencing are recorded. Task 2 can proceed without implementing or redesigning `test-integration.yml`; revisit only after the core test workflows are verified. |
| 2026-12-27 | Refined Task 2 workflows and performed static checks | [Windows workflow split 0c1f550](https://github.com/jasminsehic/usrsctp/commit/0c1f550f568e421b88073564a512392c49e219ca); [Autotools pkg-config dependencies 21ae139](https://github.com/jasminsehic/usrsctp/commit/21ae139f04d084d1e74b96064990a05146eb9588); shell helpers passed `sh -n` | Windows MSVC, NMake and MinGW tests are separate jobs; Autotools pkg-config dependencies retained. No Actions runs have been returned for branch commits; workflow verification remains open. |
| 2026-12-27 | Replaced ineffective ABI symbol filter with explicit suppression file | [suppression rules 1fb0bc9](https://github.com/jasminsehic/usrsctp/commit/1fb0bc999a839ad68b18a59e686553da48fe0251); [ABI workflow c0135b8](https://github.com/jasminsehic/usrsctp/commit/c0135b8ec75abf1cc84b5a19366fffd7cafdcd1c) | The `--keep` filter did not remove internal exported helpers from the diff. Added narrow libabigail suppression rules for `sctp*`, `m_*`, `sotryref*`, `uiomove` and `sctp_base_info`, while keeping public `usrsctp_` API symbols. New run required. |
| 2026-12-27 | Rewrote ABI workflow after malformed filter insertion | [ABI workflow repair 21dc6b5](https://github.com/jasminsehic/usrsctp/commit/21dc6b5cfe8fe4ac5df3af0e17942a487da69271); [invalid intermediate run 52126356698](https://github.com/jasminsehic/usrsctp/actions/runs/52126356698) | The malformed intermediate YAML was replaced with a complete file; the public-symbol filter is now `--keep '^usrsctp_.*'` with the two public header directories. Re-run required. |
| 2026-12-27 | Refined ABI symbol scope after first abidiff run | [ABI public-symbol filter dd5846b](https://github.com/jasminsehic/usrsctp/commit/dd5846b9048107e48742e04807a59955eabdddd7); [initial ABI run 52125640347](https://github.com/jasminsehic/usrsctp/actions/runs/52125640347) | First run showed internal exported helpers dominating the diff. Added a `usrsctp_` public-symbol filter based on the installed public header; filtered rerun required before judging compatibility. |
| 2026-12-27 | Aligned ABI workflow with libtorrent's abidiff approach | [ABI workflow commit 31b2c9f](https://github.com/jasminsehic/usrsctp/commit/31b2c9f19f8da83defa2568a79469693ada69e0c); libtorrent reference `.github/workflows/abi-check.yml` on `arvidn/libtorrent:RC_2_1` | Replaced abi-dumper/abi-compliance-checker with libabigail `abidiff`, matching baseline/candidate shared CMake builds, compatibility exit-bit handling and report artifact. No public PR comment is generated. Verification pending. |
| 2026-12-27 | Corrected feature-branch CIFuzz gating and Autotools package dependencies | [CIFuzz TSan condition 30b8263](https://github.com/jasminsehic/usrsctp/commit/30b826318d9456f9f13cf7020a0551dc6a745ed7); [Autotools pkg-config 08f22fa](https://github.com/jasminsehic/usrsctp/commit/08f22fa5c4bb3265815166d95ea17e49d6a15230) | TSan is now eligible on feature-branch pushes; pkg-config dependencies retained on ARMv7 and GNU Hurd. Earlier run attempts were cancelled by subsequent commits; the final verification run must use the register-updated branch head. |
| 2026-12-27 | Started Task 2 on `ci/separate-build-test-workflows` from PR #63 head `4b870ce1393331a450b0c74c3554ca5a2ac108e0` | Sections 3.10-3.11; branch commits [b5aec07](https://github.com/jasminsehic/usrsctp/commit/b5aec0701bf501022eaa2dd1bfe3c784cafbdd3f), [c389d8c](https://github.com/jasminsehic/usrsctp/commit/c389d8ce3455c347ccc0ca68652ba5afe108f580), [a3c7faa](https://github.com/jasminsehic/usrsctp/commit/a3c7faa5003f71858ae0b331afddd314111dbbf4), [f85fd97](https://github.com/jasminsehic/usrsctp/commit/f85fd9792672e00ace5b312eec833709294756a8), [31a25e1](https://github.com/jasminsehic/usrsctp/commit/31a25e12b1d59d227eb2c392d38e9e1cd5cfbd25), [04a4c66](https://github.com/jasminsehic/usrsctp/commit/04a4c66907eecaed138cc36bc4ddc643f2a10e79), [166d8ec](https://github.com/jasminsehic/usrsctp/commit/166d8ec4fb8e4cc3b7633fce78eae237bc8215d5), [05bfebf](https://github.com/jasminsehic/usrsctp/commit/05bfebf175713611943ffd3cec2efd4f0ddef607), [02be501](https://github.com/jasminsehic/usrsctp/commit/02be5010c45e2b7595df279daa79c3e1d24fbc45), [5cec140](https://github.com/jasminsehic/usrsctp/commit/5cec140ad0e2c02450eff718678dd1f18020c52e), [44a284c](https://github.com/jasminsehic/usrsctp/commit/44a284c4dae4325963aad6d1645aef838bc307cd), [4dfde3f](https://github.com/jasminsehic/usrsctp/commit/4dfde3f7e4d833a4b89f19a265bedea32b0b2724), [c5eb502](https://github.com/jasminsehic/usrsctp/commit/c5eb5026c58a85fbe1b2ac11d1f3fc45e1bf1c9e), [bccf896](https://github.com/jasminsehic/usrsctp/commit/bccf896709cd40e315af7b52a0369907fd59b49c), [1c97925](https://github.com/jasminsehic/usrsctp/commit/1c97925ab6dc58fca639cdae38d441cbd5611f20), [7ac57be](https://github.com/jasminsehic/usrsctp/commit/7ac57bee4b1c5103d986d200e7d77506e9112b86) | Initial separation implemented. Register reconciles 33/32 CTest counts and records the intentional reduction in redundant full-regression repetitions. Actual Actions verification remains outstanding; Task 2 stays In progress. |
| 2026-12-27 | Added the three missing CTest regression labels and documented integration-client/server investigation | [CMake label commit e0cc238](https://github.com/jasminsehic/usrsctp/commit/e0cc2385283cfdc43c09839ddbdf85500235b862); Sections 3.7-3.8 and D-13 | `test_reset_unordered` and both `close_unaccepted_child` variants are now regression-labelled. The register records current source-level client/server mapping, address classification, workflow provenance and unresolved server/lab questions. CI validation remains pending. |
| 2026-12-27 | Completed Task 1 live inventory and evidence reconciliation | [PR #782](https://github.com/sctplab/usrsctp/pull/782), head de062d2; [Cross-platform CI run 51777187909](https://github.com/sctplab/usrsctp/actions/runs/51777187909); [ABI run 51777187847](https://github.com/sctplab/usrsctp/actions/runs/51777187847); [CIFuzz run 51777187865](https://github.com/sctplab/usrsctp/actions/runs/51777187865) | Corrected CTest count/labels, Windows and Meson execution claims, Switch result, QNX/remote-lab gates, static analysis/ABI/fuzz evidence and historical Buildbot mapping. Task 1 marked Done; Task 2 remains Not started. |
| 2026-12-28 | Restored base-branch smoke coverage and corrected workflow ownership | Branch-head workflow files and run 52142661596 | NMake x86/x64 smoke targets remain; Meson smoke is restored on Ubuntu/Debian; Switch remains in build-with-cmake; QNX hard-disable removed; remote lab moved to test-integration; obsolete combined helper deleted. |
| 2026-12-28 | Expanded Cppcheck and corrected scan-build invocation | Cppcheck run 52142661732; scan-build run 52142661526 | Six Cppcheck platform models added. The first direct-model run exposed missing system defines/headers and Cppcheck 2.13 parser errors. The unix64 command was restored to the base workflow's exact compile-database flags; the additional models now include queue/time headers, a timercmp compatibility header and narrow suppressions for verified switch-default, localtime_s and internalAstError false positives. The latest branch-head run must verify the corrected matrix. The earlier scan-build result had no reports; corrected run 52144322580 intercepted compilation and produced 14 findings. The gate is implemented but not clean until findings are triaged. |
| 2026-12-28 | Added local SCTP integration peer, process runner and multi-platform workflow | [Integration workflow run 52142661637](https://github.com/jasminsehic/usrsctp/actions/runs/52142661637) | Ubuntu and Debian local integration tests passed (1/1 CTest each, five scenarios per test). Other platform jobs were in progress; opt-in external lab skipped. || 2026-12-28 | Enabled QNX CTest job and marked Switch builds explicitly | [CMake workflow run 52142661596](https://github.com/jasminsehic/usrsctp/actions/runs/52142661596) | QNX is no longer guarded by `if: false`; actual execution still depends on QNX secrets and `ACCEPT_QNX_LICENSE=true`. Switch helper passes `SCTP_SWITCH=ON` so process-based integration targets are excluded. |
| 2026-12-28 | Recorded prior completed workflow evidence and current verification gaps | [CMake build run 52127703846](https://github.com/jasminsehic/usrsctp/actions/runs/52127703846); [CTest run 52127703821](https://github.com/jasminsehic/usrsctp/actions/runs/52127703821); [Autotools run 52127703520](https://github.com/jasminsehic/usrsctp/actions/runs/52127703520); [Meson run 52127703513](https://github.com/jasminsehic/usrsctp/actions/runs/52127703513); [ABI run 52127703579](https://github.com/jasminsehic/usrsctp/actions/runs/52127703579); [CIFuzz run 52127703498](https://github.com/jasminsehic/usrsctp/actions/runs/52127703498) | CMake build/test and Autotools runs had cancellations (not build failures) and are not green; Meson 2/2 jobs and ABI passed; CIFuzz 5/5 passed. |

| 2026-12-28 | Consolidated the implementation-branch register into the canonical register branch | [canonical register update](https://github.com/jasminsehic/usrsctp/commit/de1ccabcbe8be6148c218d6c36fb0f2bbb49a4ba); [implementation-branch register removal](https://github.com/jasminsehic/usrsctp/commit/329b11fa171702cbb92ffdaba70f669981516aae) | The duplicate `CI-REGISTER.md` was removed from `ci/separate-build-test-workflows`; this `ci-register` branch is the sole register location. |

| 2026-12-28 | Corrected ABI suppression and verified the public ABI report | [ABI check run 52145282194](https://github.com/jasminsehic/usrsctp/actions/runs/52145282194) | The previous suppression used the wrong variable name. Corrected it to `system_base_info`; report now has 0 removed, 0 changed, 2 added public functions and 0 variable changes. No incompatible ABI change detected. |

| 2026-12-28 | Restored intended branch scope for Cppcheck suppression file | [temporary master addition 480c24d](https://github.com/jasminsehic/usrsctp/commit/480c24d4207a8bc8bf92183cbc845d28a6894ca3); [master tree restoration bc87dcd](https://github.com/jasminsehic/usrsctp/commit/bc87dcd10a65c25ccc028ede8bd74c4156fade92); [feature-branch addition fd09ac3](https://github.com/jasminsehic/usrsctp/commit/fd09ac383d95acc7441e8242cae278f47f78638c) | A missing branch argument briefly created `.cppcheck-suppressions` on the fork's default `master` branch. The file was immediately deleted from master and recreated only on `ci/separate-build-test-workflows`. Master’s file tree is restored; the create/delete commits remain in its history. |

| 2026-12-28 | Verified local integration suite on FreeBSD and NetBSD; Switch baseline remains green | [integration run 52146414738](https://github.com/jasminsehic/usrsctp/actions/runs/52146414738); [CMake build/Switch run 52146414647](https://github.com/jasminsehic/usrsctp/actions/runs/52146414647) | The expanded 13-scenario local integration CTest passed on FreeBSD 15 and NetBSD 10. The external SCTP lab remained skipped by its opt-in gate. The standard Switch suite passed all 35 invocations. More integration platforms are still running/queued; Switch-specific integration adapter is pending. |

| 2026-12-28 | Restored RelWithDebInfo CTest coverage on Ubuntu and macOS | [test-cmake workflow change 4e3fe0f](https://github.com/jasminsehic/usrsctp/commit/4e3fe0f743227c0cd65d3d867eefe4377f8b4e5f) | The old 36-job matrix executed CTest for both Debug and RelWithDebInfo. The separated test workflow now repeats the six feature configurations in RelWithDebInfo on Ubuntu and macOS, preserving same-job build/test and avoiding a coverage reduction. New run required. |

| 2026-12-28 | Restored unfiltered CTest execution across the original 36 build-matrix configurations | [matrix test mode c7d4e2b](https://github.com/jasminsehic/usrsctp/commit/c7d4e2b8f411c9b2d40736b3aaab4288e0cb9753); [test workflow 6dd219d](https://github.com/jasminsehic/usrsctp/commit/6dd219da30f89832e7e09797999b1bcf5e85cba4) | Added `matrix-test` mode to run every registered non-integration CTest in each of the six feature configurations. Ubuntu and macOS run Debug and RelWithDebInfo; Windows MSVC x64 uses unfiltered CTest (Windows registrations remain smoke-only). The dedicated integration suite remains separate. New run required. |

| 2026-12-28 | Reconciled branch-head workflow results, NMake provenance and QNX integration coverage | [CMake build 52147506072](https://github.com/jasminsehic/usrsctp/actions/runs/52147506072); [CTest 52147506192](https://github.com/jasminsehic/usrsctp/actions/runs/52147506192); [Autotools 52147506078](https://github.com/jasminsehic/usrsctp/actions/runs/52147506078); [Meson 52147506058](https://github.com/jasminsehic/usrsctp/actions/runs/52147506058); [Cppcheck 52147506113](https://github.com/jasminsehic/usrsctp/actions/runs/52147506113); [scan-build 52147506049](https://github.com/jasminsehic/usrsctp/actions/runs/52147506049); [ABI 52147506172](https://github.com/jasminsehic/usrsctp/actions/runs/52147506172); [CIFuzz 52147506051](https://github.com/jasminsehic/usrsctp/actions/runs/52147506051); [integration 52147506066](https://github.com/jasminsehic/usrsctp/actions/runs/52147506066) | NMake passed x86/x64 in the fork; upstream master has no NMake test target or Actions workflow. Switch passed 35 invocations. QNX 8.0/QEMU passed 34/34 CTest cases, including local integration test #34. CMake build/test mostly passed but macOS/Apple SDK jobs were cancelled; Autotools passed nine jobs with macOS cancelled; Meson 2/2, ABI and CIFuzz 5/5 passed. Cppcheck passed unix64/unix32/mips32 and failed three Windows models on parser errors/format diagnostics. scan-build ran and produced 14 reports; `--status-bugs` made the job fail. Local integration passed on Debian, Ubuntu, macOS, FreeBSD, NetBSD, OpenBSD, DragonFlyBSD, OpenIndiana and Raspberry Pi ARMv7; failed on MSVC, MinGW and GNU Hurd; external lab skipped. The local harness uses loopback `127.0.0.1` and `::1` with dynamically selected high UDP/SCTP ports, not the private Buildbot/lab addresses. |
| 2026-12-28 | Decision: separate Switch build and execution responsibilities | Current combined job: `.github/workflows/build-with-cmake.yml`, job `devkitPro`; helper `.github/scripts/build-devkitpro.sh` | The combined job is not required by devkitPro or `switch2pc`. Split into a build job producing the library and CTest-derived NRO artifacts, and a test job consuming those artifacts and executing them through `switch2pc`. Preserve the 35-test baseline. Add an IPv4 integration adapter using a native host server plus Switch NRO clients; assess IPv6 separately. |

## 8. Open questions that require evidence before final decisions

1. **Branch-head workflow verification:** At implementation head `d03129924e910094f1e0e5db47245c39593fc777`, all workflows were checked. See the 2026-12-28 ledger entry. CMake build/test and Autotools had macOS/Apple SDK jobs cancelled; Cppcheck, scan-build and some integration jobs failed. Fresh runs after fixes are required.
2. **RelWithDebInfo runtime coverage:** The separated CTest workflow was expanded to preserve both Debug and RelWithDebInfo execution on Ubuntu/macOS. Confirm the latest run results; this is no longer a design decision.
3. **CTest inventory:** The base native full-feature inventory was 33 tests (2 smoke, 31 regression). The new integration registration adds one only when IPv4+IPv6 are enabled and `SCTP_SWITCH` is not set, giving 34 in the full native configuration. Verify discovered/executed counts from live output on each platform.
4. **Historical Buildbot detail:** Can more worker logs or factory definitions be recovered for NetBSD, OpenBSD, macOS, Raspberry Pi ARM, Ubuntu and Windows? The FreeBSD build-63 client sequence is known, but the full server-side setup and exact command arguments are not.
5. **Remote lab provenance and reachability:** The job was present in the fork base but not upstream master. Its exact introducing commit remains unknown. The private IPv4 endpoint `10.0.11.80` requires a network route not configured by the standard GitHub-hosted workflow; determine whether a private runner/network is intended before enabling the external job.
6. **Regression platform set:** Which platforms can reliably execute the full CTest suite, and which should run a defined subset?
7. **Windows compatibility helper ownership:** Which declarations belong in the existing `platform_helpers.h`, and which are specific compatibility shims? Decide based on semantic ownership, not line-count consolidation.
8. **Switch IPv6 and integration:** Which IPv6 tests are technically possible under devkitPro/libnx? The process-based integration harness is excluded because an NRO cannot spawn peer processes. Inspection of pinned `switch2pc` confirms `bsd:u` maps guest sockets to host sockets, so an adapter should run a native host server and IPv4 NRO clients through `switch2pc`.
9. **QNX execution:** Resolved for the current run: QNX 8.0 built and ran all 34 registered CTest cases under QEMU; `test_integration_clients` passed as test 34. Keep secrets/license acceptance documented for future runs.
10. **Cppcheck matrix:** Latest run 52147506113: unix64, unix32 and mips32 passed; win32A, win32W and win64 failed with internalAstError diagnostics in `sctp_indata.c`, `sctp_input.c` and `sctp_timer.c`, plus Windows-model format warnings in `http_client_upcall.c`, `tsctp_upcall.c` and `test_reset_unordered.c`. Review version/header/model setup before adding suppressions.
11. **scan-build:** The corrected run 52144322580 shows analyzer interception and produced 14 findings (7 null dereferences, 2 memory leaks, 4 use-after-free, 1 dead assignment), all in files unchanged from the implementation base. Review each path, distinguish real defects from analyzer limitations, and compare with historical Buildbot flags if recoverable. No suppression has been added.
12. **ABI baseline:** The current workflow uses 0.9.5.0 as the fixed baseline. Corrected run 52145282194 found no incompatible change, two compatible public API additions and no remaining internal variable differences. Any future baseline change requires an explicit decision.
13. **Fuzzing gate:** CIFuzz run 52127703498 passed 5/5 jobs. Confirm the newer run after the latest workflow changes before declaring the release gate green.

Do not resolve these questions by assumption. Record the evidence and decision in Sections 6 and 7.


## 9. Change-control rules for this register

- Keep the numbered task IDs stable. Add new tasks at the end; do not renumber existing tasks when one is completed.
- Update a task's status only when its evidence supports the status.
- For every completed task, record the relevant commit(s), workflow run(s), exact test/build results and any accepted exclusions.
- If scope or architecture changes, add a decision-log entry with the reason and update affected task DoD items.
- Keep this document focused on the 0.9.6.0 release-candidate CI mission. Do not turn it into a general project roadmap.
- Keep this file on the `ci-register` branch; do not add a copy to implementation branches.
- The register is a design and progress record; it does not itself implement, enable or merge any CI changes.


## Follow-up decisions and evidence (2026-12-28)

Implementation branch: `ci/separate-build-test-workflows`.

Latest workflow restructuring commit: `a35766403476f1b7e35f64c8d162ce6401a68b77`.

### Build and test ownership changes

- NMake is build-only. Removed the fork-added `test:` target from `programs/Makefile.nmake` and removed the NMake x86/x64 test job from `test-cmake.yml`. NMake build steps remain in `build-with-cmake.yml`.
- Meson is build-only. Removed `meson test` from both Linux jobs and added macOS 15 Intel and FreeBSD 15 build jobs. The Meson matrix now covers Ubuntu, Debian Forky, macOS and FreeBSD.
- QNX build remains in `build-with-cmake.yml`, but CTest ownership moved to a dedicated QNX job in `test-cmake.yml`. It retains the same QNX 8.0 toolchain, Debug + INVARIANTS + IPv4 + IPv6 configuration, build, and CTest execution. The preceding successful run on QNX discovered 34 tests and passed all 34, including `test_integration_clients`.
- Switch remains excluded from `test-integration.yml`. The devkitPro workflow is now split into a build job that cross-compiles the library and creates CTest-derived NRO applications, and a dependent test job that downloads those artifacts and executes them with `switch2pc`. The test job enforces the existing total of 35 invocations. Artifacts are retained for one day only.
- Removed the opt-in `remote-lab-tests` job from `test-integration.yml`. Upstream `sctplab/usrsctp` master currently has only `build-with-cmake.yml` and `cifuzz.yml` in `.github/workflows`, and its current recursive tree has no Buildbot or external-lab configuration paths. However, upstream history proves that Buildbot testing existed: PR [#305](https://github.com/sctplab/usrsctp/pull/305), from branch `buildbot-test-extension`, changed `http_client` and `http_client_upcall` to distinguish timeout and connection-refused results for Buildbot tests; related commits explicitly mention Buildbot tests and debugging. This is historical evidence for client integration testing, but it does not identify the private lab addresses/ports or prove that the fork's `st_client` scenario matches that setup. The opt-in external-lab job and its current endpoint defaults were added in this fork and remain removed pending recovery of the original Buildbot configuration or confirmation of the real server endpoints.

### Static analysis findings from run 52147506049 / 52147506113

- scan-build intercepted Clang compilation and completed its analysis. It emitted 16 warning diagnostics; the job failed because `--status-bugs` returns non-zero when findings exist. This is a findings gate, not an analyzer setup failure.
- scan-build reported potential use-after-free in `sctp_asconf.c`, `sctp_indata.c` and `user_mbuf.c`; potential null dereferences in `sctp_input.c`, `sctp_output.c` and `programs/test_callback_reentrancy.c`; potential leaks in `sctp_indata.c` and `sctp_output.c`; and one dead store in `programs/test_getaddrs.c`. The count is four possible use-after-free reports, seven possible null dereferences, four possible leaks and one dead store. These are untriaged analyzer reports, not confirmed defects. Review ownership/refcount paths before fixes or suppressions. The new `test_callback_reentrancy.c` null-pointer report needs explicit review.
- Cppcheck unix64, unix32 and mips32 passed. win32A, win32W and win64 each completed 62-file scans and reported the same three internal AST errors: `sctp_indata.c:2616` (AST parent for `asoc`), `sctp_input.c:2722` (three-operand `timercmp` expression) and `sctp_timer.c:544` (AST parent for `now`). These are parser failures under Linux-hosted Windows platform models, not proof that the C source is invalid. Windows-model format diagnostics in `http_client_upcall.c` and `tsctp_upcall.c` (`%zd` with an `int`) require separate type review. Do not broadly suppress or change SCTP code to silence parser failures.
- The Cppcheck Windows scans use Linux-hosted `sys/queue.h` and `sys/time.h` headers plus `.github/cppcheck/compat.h`; they are platform-model scans, not native Windows compiler runs. Next diagnostic step is to record the exact Cppcheck version and isolate the parser errors with corrected platform-compatible headers/macros.

### Integration failures from run 52147506066

- MSVC x64 and MinGW x64 both failed in `test_integration_clients`. There are two distinct Windows issues in the logs: (1) the runner calls `_spawnv(_P_NOWAIT)` and then `OpenProcess`, which returns error 87 (`ERROR_INVALID_PARAMETER`) even though the AF_CONN server reaches `READY`; process tracking is broken and should be replaced with a reliable process-handle API such as `CreateProcess` or the CRT's process-handle mode. (2) the IP-mode server fails both IPv4 and IPv6 `usrsctp_bind` calls with `address not available` when binding specifically to loopback. That is separate from process tracking and points to Windows local-address registration/bind semantics in the new test server; test wildcard bind or explicitly register loopback addresses before changing library code. Client timeouts follow. Both jobs timed out before their x86 phase, so no x86 integration result is available.
- GNU Hurd's integration run completed the local build and launched the tests, but positive IPv4/IPv6 HTTP client scenarios timed out after the server printed `READY` and the client emitted INIT packets. Negative wrong-port scenarios passed only because they also timed out, so those results do not demonstrate correct negative-path behavior. The Hurd integration result is invalid until positive loopback UDP-encapsulated SCTP connectivity works. The wrong-port cases are false reassurance in this state: they pass because the client times out, the same failure mode as the positive cases. The Hurd CMake build job is separate and does not establish integration success.
- The Windows and Hurd failures are harness/platform-integration investigations, not reasons to remove those platforms from build coverage.

### QNX persistent cache investigation

- The pinned `big14way/setup-qnx` action currently supports only its encrypted GitHub Actions cache. It stores `sdp.tar.zst.enc` and its HMAC sidecar under a fixed key `setup-qnx-sdp-800-${arch}-v1`. It does not expose an S3, Azure Blob or other external cache backend.
- The cached SDP archive is encrypted (AES-256) and HMAC-checked using `cache-passphrase`. The action restores it from GitHub Actions cache, otherwise downloads/installs the SDP and saves the encrypted archive. GitHub cache eviction is therefore the likely reason repeated QNX installs occur; changing the CTest job placement alone will not fix it.
- Candidate durable backend: a private S3-compatible object store (AWS S3 or Cloudflare R2), with versioning, restricted workflow access and the already-encrypted archive only. Prefer GitHub OIDC to short-lived cloud credentials where supported. Keep the passphrase in GitHub Secrets. Do not store an unencrypted QNX SDP or publish the archive as a public artifact. Confirm QNX licence terms for persistent third-party storage before implementation.
- Implementing this requires a small fork/extension of `setup-qnx` (or a wrapper around its pack/unpack scripts) because the current action has no external-cache inputs. Preserve the current GitHub cache as an optional fallback until the external cache is proven reliable.

### Current validation status

Commit `1d8fe4a49716b36c9e143a86ee9758933713d64f` introduced the workflow split and removal decisions. Commit `a35766403476f1b7e35f64c8d162ce6401a68b77` clarified the QNX build-only job label. Workflow runs for the latter commit were queued/in progress when recorded; do not mark the new Switch split, QNX move, Meson expansion or NMake removal as validated until those runs complete.


### Diagnostic line-level detail

The latest scan-build run `52192107291` reproduced all 16 warning diagnostics:
- Use-after-free: `sctp_asconf.c:1577`, `sctp_indata.c:2377`, `sctp_indata.c:2413`, `user_mbuf.c:226`.
- Null dereference: `sctp_input.c:5039`, `5480`, `5811`, `5880`; `sctp_output.c:8224`, `8232`; `programs/test_callback_reentrancy.c:190`.
- Potential leak: `sctp_indata.c:920`, `953`; `sctp_output.c:4320`, `4821`.
- Dead store: `programs/test_getaddrs.c:82`.

Cppcheck run `52192107296` is using Ubuntu 24.04's packaged Cppcheck `2.13.0-2ubuntu3` (version 2.13.0). The win32W job reproduced:
- `sctp_indata.c:2616:22`: internal AST error, `asoc` has no parent.
- `sctp_input.c:2722:5`: internal AST error, `if` has no two operands at `timercmp(&now, &time_entered, <)`.
- `sctp_timer.c:544:34`: internal AST error, `now` has no parent.
- `http_client_upcall.c:135` and `tsctp_upcall.c:266,275`: `%zd` argument type reported as signed int rather than `ssize_t`.
- `test_reset_unordered.c:241`: `%c` argument type reported as `__END_DECLS`, strongly suggesting Linux host-header contamination in the Windows model.


### Follow-up run status (2026-12-28, run 521921...)

- The Switch build job completed successfully: 35 NRO applications were generated across the invariants and standard configurations. The dependent Switch test job was queued at the last check; execution of all 35 apps is not yet confirmed.
- Meson passed on Ubuntu 24.04, Debian Forky and FreeBSD 15. The new macOS 15 Intel job was still queued.
- ABI check passed.
- The new QNX build-only job and QNX CTest job were still queued. The QNX CTest move is therefore not yet validated.
- CMake tests and integration jobs were still running/queued. Do not infer success from job creation.
- Cppcheck win32W reproduced the three AST errors and three Windows-model format diagnostics using Ubuntu's Cppcheck 2.13.0 package. Other matrix models were pending at the last check.
- Clang scan-build reproduced the same 16 warnings and failed at the `--status-bugs` gate.

### Buildbot provenance clarification

The upstream README historically linked to the public Buildbot console at `http://buildbot.nplab.de:18010/#/console`. Together with PR #305 and the historical commits above, this confirms the old Buildbot service and its testing activity existed. It still does not identify the private IPv4/IPv6 lab endpoints now used as defaults in the fork's opt-in workflow.


## QNX R2 Worker cache proposal (deferred, 2026-12-28)

The user supplied a proposed approach to avoid repeated QNX SDP downloads without forking or modifying `big14way/setup-qnx`. Record this as a later implementation plan; do not implement it yet.

### Proposed cache-hit path

1. Use the existing QNX setup action's install directory, believed to be `$HOME/qnx800`, and verify the exact path and environment contract from the pinned action before implementation.
2. Add a workflow step that asks a private Cloudflare Worker for the QNX archive from private R2 storage.
3. On a cache hit, download and unpack the archive directly on the runner into the same install directory and recreate the exact QNX environment variables and PATH entries that `big14way/setup-qnx` normally exports (verify all values from the pinned action source).
4. Export `cache-hit=true` and conditionally skip `big14way/setup-qnx` using `if: steps.r2-cache.outputs.cache-hit != 'true'`.
5. On a miss, run the existing pinned `big14way/setup-qnx` action normally, then pack the installed SDK and upload it to R2.
6. Keep the current GitHub Actions cache as a fallback until R2 restore/save is proven reliable.

### Proposed R2 upload security and size handling

- Do not stream multi-gigabyte uploads through the Worker request body. The proposal assumes Cloudflare Workers Free plan has a 100 MB request-body limit.
- The Worker should act as a short-lived (five-minute) presigned URL dispenser:
  - Runner authenticates to Worker with a write token and requests a presigned R2 PUT URL for the fixed QNX object key.
  - Runner uses `curl -T` to upload the archive directly to R2.
  - For downloads, Worker may stream from R2 or return a short-lived presigned GET URL.
- Proposal assumes `tar --zstd -3` compresses the installed 6 GB tree to approximately 2.0–2.8 GB, under the 5 GB single-PUT threshold. Measure actual archive size before relying on single PUT; implement multipart upload if the archive can exceed the R2 single-operation limit.
- Do not expose S3 credentials to the runner if presigned URLs can be issued by the Worker. Keep read/write Worker tokens in GitHub Secrets.
- Store only a private archive; preserve QNX licence compliance and avoid publishing the SDK or unencrypted contents.
- Verify Cloudflare plan limits, R2 S3-compatible signing requirements, archive integrity, permissions, and QNX licence conditions before implementation. The stated 100 MB Worker limit, 5 GB PUT limit, and archive-size estimate are proposal assumptions to revalidate against current Cloudflare documentation at implementation time.

### Required verification before coding

Inspect the pinned `big14way/setup-qnx` action source at commit `b0e7a08b64eb49509f5f0255f0de1f8833e2f43e` for:
- Actual install directory (including whether it is `$HOME/qnx800`, `$HOME/qnx710`, or runner temp).
- Exact `QNX_HOST`, `QNX_TARGET`, `QNX_CONFIGURATION_EXCLUSIVE`, `QNX_SHARED_INSTALLATION`, `PATH`, and any other exported environment values.
- Archive format, permissions, symlinks, ownership, executable bits and any environment state not captured by simply archiving the install directory.
- Whether the action's own encrypted GitHub cache archive can be reused as the R2 object, avoiding a second archive format.

The two QNX CI jobs passed on commit `a35766403476f1b7e35f64c8d162ce6401a68b77`: CMake build QNX job `161394073132` and QNX CTest job `161394122653`. They were subsequently disabled with `if: false` in both `.github/workflows/build-with-cmake.yml` and `.github/workflows/test-cmake.yml` on implementation branch commits `ba4bbbba1dfaab6de82fa0190a08766db649b126` and `c2562dc367adaeaa258fad006c38331bdd13b998`. Keep both jobs defined for later reactivation.


## CI review: base-branch comparison, matrices, scripts and analyzer triage (2026-12-28)

### Base branch compared

Comparison target: `feature/windows-ctest-coverage` (the implementation branch's base), not upstream master.

The base branch had three principal workflow files:
- `.github/workflows/build-with-cmake.yml`: broad cross-platform workflow combining Autotools, CMake feature-matrix builds and CTest, plus Meson smoke tests on Ubuntu/Debian, Apple SDK builds, Windows MSVC/NMake/MinGW, and an opt-in remote-lab test job.
- `.github/workflows/abi-compatibility.yml`: ABI comparison using `abi-dumper` and `abi-compliance-checker`.
- `.github/workflows/cifuzz.yml`: fuzz build and smoke/full-corpus/sanitizer tests.

The current branch separates these responsibilities into `build-autotools.yml`, `build-meson.yml`, `build-with-cmake.yml`, `test-cmake.yml`, `test-integration.yml`, `cppcheck.yml`, `scan-build.yml`, `abi-check.yml`, and `cifuzz.yml`. The fork-added `build-unix.sh` orchestration was split into `build-autotools.sh` and `cmake-feature-matrix.sh`. Switch-specific conversion and packaging remains in `build-devkitpro.sh`.

### Important base-coverage divergence to resolve

The base `build-unix.sh` ran CTest smoke tests for all six CMake configurations, and regression-labelled tests once in the full IPv4+IPv6+INVARIANTS configuration. The current `test` mode preserves this pattern on Debian and the BSD/Hurd/ARM/illumos test jobs.

However, the Ubuntu and macOS `matrix-test` mode currently runs every registered non-integration CTest test in all six configurations. This is broader than the base branch's smoke-all-configurations plus regression-once policy. It adds runtime and duplicates some test execution. Unless there is a deliberate reason to test the entire suite in every feature combination, revert Ubuntu/macOS to the base coverage policy: smoke on all six, regression on the full configuration, with the existing Debug and RelWithDebInfo build-type coverage preserved.

The base branch ran `meson test --suite smoke --print-errorlogs` on Ubuntu and Debian Forky. The user deliberately removed Meson test execution in the current design and has explicitly confirmed that it must remain removed. The current `build-meson.yml` is build-only by decision; do not restore Meson test invocations or classify their absence as an outstanding coverage gap.

The base ABI workflow used `abi-dumper` + `abi-compliance-checker`; current `abi-check.yml` uses `abigail-tools` / `abidiff`. These are different tools and comparison semantics, not a direct mechanical rename. Current ABI check passed, but if strict continuity with the base ABI gate is required, compare the suppression policy and public-symbol handling before declaring it equivalent.

CIFuzz was retained and expanded with additional fuzz and sanitizer checks. Windows MSVC/NMake/MinGW build coverage remains, with NMake tests intentionally removed per user decision. Switch remains build/test split and is not part of local integration.

### Matrix workflow explanation and overlap

- `build-with-cmake.yml` has platform-specific build jobs and a platform × configuration matrix (Ubuntu, macOS, Windows) to check compiler/build compatibility across Debug/RelWithDebInfo and IPv4/IPv6/invariants combinations. Apple SDK is a separate 3-entry matrix for iOS, tvOS and watchOS.
- BSD, Debian, Hurd, OpenIndiana and Raspberry Pi CMake jobs use the six-configuration loop in `cmake-feature-matrix.sh`; that is a shell-driven matrix, not a GitHub Actions matrix.
- `test-cmake.yml` is a distinct test responsibility. It rebuilds the relevant configuration in the same job before running CTest, because build artifacts from separate platform/compiler jobs are not safely interchangeable. This means some compilation is intentionally repeated between build-compatibility and test workflows; it is not duplicate test execution.
- `test-integration.yml` builds only the full IPv4+IPv6+INVARIANTS configuration and runs only CTest tests labelled `integration`. Switch is excluded. It does not intentionally overlap with ordinary smoke/regression CTest selection.
- `cppcheck.yml` matrix entries are static-analysis data models (unix64, unix32, win32A, win32W, win64, mips32), not six test suites. Each entry checks source under a different type/define model.
- `scan-build.yml` is a separate Clang path-sensitive analyzer build, not another runtime test suite.
- `abi-check.yml` compares ABI and does not execute CTest.
- `cifuzz.yml` executes fuzzers and sanitizer regressions; those are separate dynamic analyses and may intentionally exercise some of the same code as CTest, but are not duplicate CTest cases.

### Shell script rationale

- `.github/scripts/cmake-feature-matrix.sh` centralizes the six CMake feature combinations, compiler/generator selection, build/test mode selection, per-step timeouts and optional cleanup. CMake presets alone cannot replace the cross-platform orchestration, timeout watchdog and distinct smoke/regression/integration selection. It could be rewritten as YAML matrix jobs, but that would duplicate shell logic and increase workflow YAML.
- `.github/scripts/build-autotools.sh` centralizes `bootstrap`, `configure`, and `make` across Unix-like platforms, selects `make` vs `gmake`, and provides a watchdog with optional OS-specific process diagnostics. Those are Autotools tasks, not CMake tasks; CMake cannot run or validate the Autotools build.
- `.github/scripts/build-devkitpro.sh` is materially necessary for Switch: the cross-compiled CTest executables cannot run as host processes. It queries CTest registrations and CMake File API metadata, recompiles the registered test sources into Switch NRO applications with wrapper entry points and target flags, and emits a manifest consumed by `switch2pc`. CMake/CTest does not natively convert cross-compiled test executables to NRO or orchestrate the Switch emulator.
- The existing `fuzzer/*.sh` scripts are part of the OSS-Fuzz integration and are not new CI orchestration wrappers.

These scripts are not intrinsically required by CMake. The first two could be inlined into workflow YAML, but their repeated logic is clearer and more consistent when shared. The Switch script performs platform-specific work that cannot be expressed by ordinary CMake build/test commands alone.

### Static-analysis triage
Clang scan-build findings from run `52192107291` were reviewed against the source at the same branch head:

- `user_mbuf.c:226` (`m_free`): **false positive, high confidence**. The function saves `m->m_next` into local `n` before freeing `m`, then returns the saved pointer. This is the conventional mbuf free-and-advance contract; it does not dereference the freed object.
- `sctp_indata.c:920` (`nc` leak): **likely false positive**. `nc` is inserted into `strm->uno_inqueue` and marked `on_strm_q`; in the alternate branch it becomes the active `control` and processing restarts. It is freed only when not queue-owned. The analyzer does not model the queue ownership transfer.
- `sctp_indata.c:953` (`control` leak): **likely false positive**, but inspect the queue/read-queue ownership paths if changing this function. The return follows read-queue delivery/partial-delivery ownership; the caller is not expected to free a control entry transferred to the read queue.
- `sctp_indata.c:2377,2413` (`liste` use-after-free): **likely false positive**. The reset entry is removed from `resetHead`, used for deferred response, freed, and immediately replaced with `TAILQ_FIRST(&resetHead)` before the next loop condition or later use. The warning appears to lose track of that reassignment/queue mutation.
- `sctp_asconf.c:1577` (queue entry use-after-free): **likely false positive, medium confidence**. `sctp_asconf_process_param_ack()` removes `aparam` from `asconf_queue` before freeing it. The next ACK parameter calls `sctp_asconf_find_param()`, which begins a fresh `TAILQ_FOREACH` from the queue head. The later implicit-ACK pass uses `TAILQ_FOREACH_SAFE`. No stale `aa` use is evident in the source; verify with an isolated analyzer trace before suppressing.
- `sctp_input.c:5039` and `5480` (`*netp) null dereference): **false positive, high confidence for this call graph**. `sctp_process_control()` is static and its only call passes the address of the caller's local `net` variable (`&net`); the analyzer analyzes this `noinline` function without preserving that call-site non-null fact. This is not a conditional-compilation issue.
- `sctp_input.c:5811,5880` (`stcb) null dereference): **likely false positive, medium confidence**. These accesses are nested under `net != NULL` after association lookup. Lookup paths populate `netp` from an association's address list; the code relies on the invariant that a non-NULL network path belongs to a non-NULL TCB. Confirm that invariant in all lookup helpers, especially the special-address path, before adding an assertion or suppressing.
- `sctp_output.c:8224,8232` (`dchkh` / `ndchkh`): **likely false positive**. The pointers are selected by the same `idata_supported` branch that dereferences them: DATA uses `dchkh`, I-DATA uses `ndchkh`. The analyzer does not preserve the correlation between the condition and the selected typed pointer. Check `chk->data` validity as an invariant; no branch mismatch is visible.
- `sctp_output.c:4320,4821` (`iproute.ro_rt` leak): **potential real leak; investigate/fix**. In the out-of-association path, `ro` may refer to stack-local `iproute`; route lookup can acquire `ro_rt`, then the UDP-encapsulation-disabled early return calls `sctp_handle_no_route()`, which only updates persistent `net` state and does not release a stack-local route reference. The IPv4 and IPv6 branches need a common cleanup on this error return when `ro == &iproute` and `ro->ro_rt != NULL`. This is the strongest library-code candidate among the warnings.
- `programs/test_callback_reentrancy.c:190`: **test robustness issue / likely analyzer false positive for zero-length callbacks**. The loop dereferences `bytes[i]` only when `i < length`; the terminal association-down callback with `data == NULL` and `length == 0` is handled earlier. Add an explicit `length > 0 && data == NULL` error check to make the test contract clear and remove ambiguity.
- `programs/test_getaddrs.c:82`: **real dead-store warning, trivial cleanup**. The assignment to `n` is used only in the comparison; no later code reads the value. Remove the assignment and compare the function result directly.

Recommended scan-build response: do not blanket-suppress. First fix the two clear test cleanups, investigate and likely fix the two local-route cleanup paths, then rerun scan-build. Keep the remaining queue/call-graph reports documented as reviewed false positives only if a rerun confirms the same paths.

### Cppcheck Windows-model triage

The Windows-model scans are incorrectly provisioned for reliable Windows source analysis. They run on Ubuntu, use `--platform=win32A/win32W/win64`, but force-include Linux `sys/queue.h` and `sys/time.h`, add `/usr/include/bsd`, and do not use MinGW Windows headers. The Windows model's format diagnostics (`%zd` reported as `int`, and `%c` reported as `__END_DECLS`) are consistent with host-header/type contamination.

The AST errors at `sctp_indata.c:2616`, `sctp_input.c:2722` (`timercmp`) and `sctp_timer.c:544` (`now`) are also consistent with Cppcheck 2.13.0 parsing Linux `sys/time.h` macro definitions under a Windows platform model. The Windows jobs include `.github/cppcheck/compat.h`, but that shim only defines `timercmp` when absent; it does not replace the Linux header's other time macros or correct the host ABI declarations.

The Windows models have been reworked to use actual MinGW-w64 compiler predefined macros and compiler-reported include paths, with no compilation database. The next run must establish whether this direct-analysis setup resolves the parser errors; do not treat prior Windows-model diagnostics as source defects until the corrected run is reviewed.

### Windows and Hurd integration recommendations

- Windows server-side SCTP endpoints currently bind explicitly to `127.0.0.1` and `::1`. The test clients should continue targeting those loopback destinations. The failure is in `usrsctp_bind()` on the server endpoint, not in the host UDP socket's loopback bind. Try wildcard SCTP listener bind (`INADDR_ANY` / `in6addr_any`) on all platforms while retaining loopback client destinations. This standardizes the server setup and avoids depending on per-platform local-address registration for a listener. It does not remove loopback routing from the test. If explicit local-address binding coverage is desired, keep a separate focused bind test rather than forcing every integration listener to bind loopback.
- Verify that wildcard SCTP bind actually accepts packets addressed to loopback on Windows and all BSD/Linux platforms before adopting it globally. Keep the old explicit-loopback mode available for A/B diagnostics until this is demonstrated.
- Windows child process handling remains a separate issue: replace the `_spawnv(_P_NOWAIT)` + `OpenProcess` combination with `CreateProcess` and retain the returned process handle. This should be fixed independently of wildcard binding.
- Hurd log evidence: the server prints `READY`, the client emits repeated INIT attempts through `lowlevel_output`, and no successful association response arrives; after six retransmission errors it reports `SCTP_CANT_STR_ASSOC` / connection timeout. This establishes packet-path/UDP encapsulation failure after listener setup, not a bind failure. Next diagnostics should log the server's actual UDP encapsulation receive path and local/remote UDP port values, plus packet counters at both endpoints. Verify the Hurd loopback UDP path and whether the library's internal UDP encapsulation socket receives the client's packets. Keep negative wrong-port cases from being counted as valid until the corresponding positive case passes.

### QNX job pause

The QNX build and CTest jobs both passed on `a357664`. They are now retained but disabled with job-level `if: false` on implementation commits `ba4bbbba1dfaab6de82fa0190a08766db649b126` (build job) and `c2562dc367adaeaa258fad006c38331bdd13b998` (test job). The latest workflow set after these commits is a fresh run; QNX should be skipped there.


## Follow-up decisions and analyzer work (2026-12-28)

### Meson is deliberately build-only

The user explicitly confirmed that Meson tests were removed deliberately and does not want them restored. The current `build-meson.yml` is a build-only compatibility matrix. Do not add `meson test`, a Meson test workflow, or Meson test invocations elsewhere. The previous base-branch comparison note that described Meson smoke tests as a missing coverage gap is superseded: removal is an intentional decision, not an outstanding issue. Keep the distinction clear: Meson build compatibility is checked; Meson runtime tests are not part of the selected CI policy.

### Upstream master matrix (not the fork base)

Upstream `sctplab/usrsctp` master `build-with-cmake.yml` uses a single Cartesian GitHub Actions build matrix:
- Platforms: Ubuntu, macOS, Windows (3)
- Build types: Debug, RelWithDebInfo (2)
- `sctp_invariants`: ON/OFF (2)
- `sctp_inet6`: ON/OFF (2)
- `sctp_inet`: ON/OFF (2)
- `sctp_debug`: ON/OFF (2)

This is 3 × 2 × 2 × 2 × 2 × 2 = 96 build/install combinations. Each configures CMake, builds and installs; it does not run CTest. Upstream also has a separate CIFuzz workflow. Its matrix is therefore a build-compatibility matrix, not a runtime-test matrix. The fork's six deliberate IPv4/IPv6/INVARIANTS combinations and separate test responsibilities are a different, more selective runtime strategy. Do not compare the six-feature configuration matrix as though it were intended to reproduce upstream's full Cartesian build matrix; keep the upstream build axes and the selected fork runtime policy separately documented.

### ABI gate clarification

The current ABI gate is an intentional, completed redesign, not an identified broken equivalence. It compares the same fixed `0.9.5.0` baseline against the candidate on Ubuntu x86_64/GCC, builds both shared libraries with debug information, installs them, and runs libabigail `abidiff` with both public header directories supplied.

The reviewed `.github/abi-suppressions.txt` excludes internal implementation symbols (`^sctp.*$`, `^m_.*$`, `sotryref`, `uiomove`, and `system_base_info`). It does not suppress the public `usrsctp_*` API namespace. The workflow interprets libabigail's exit bits so incompatible changes fail the job, while compatible/non-incompatible changes remain visible in the report. The ABI job passed in the recorded run set.

The former base workflow used `abi-dumper` plus `abi-compliance-checker`; the current workflow uses libabigail. This is a deliberate tooling change, not evidence of a known ABI regression. The remaining distinction is that two independent ABI engines can classify edge cases differently; the current workflow is the chosen gate and has been built and validated. Do not describe ABI equivalence as unresolved or imply the new workflow is unproven merely because the tool names differ. If a future release decision requires strict parity with the old engine, that can be tested separately, but it is not a current blocker.

### Latest source changes for scan-build triage

Changes on `ci/separate-build-test-workflows`:
- `e38513e`: removed the unused `n =` assignment in `test_getaddrs.c`.
- `1429e7b`: added an explicit non-null data check before the receive callback reads a positive-length payload in `test_callback_reentrancy.c`.
- `0fb139a`: guarded optional `netp` dereferences in SCTP control processing and guarded the TCB-dependent MTU update when association lookup may not produce a TCB.
- `2ad587b`: moved DATA/I-DATA typed pointer initialization into the corresponding guarded branch, so pointer selection and dereference share the same condition.
- `cb72d15`: saved the next stream-reset queue entry before freeing the current entry, making the queue ownership transition explicit.

The two test findings (dead store and callback null dereference) are directly fixed. The input/output null-pointer reports are addressed by defensive control flow, not suppressed. The reset-list UAF path has been restructured so the next queue pointer is captured before free.

Remaining analyzer reports judged false positives:
- `sctp_asconf.c`: queue entry is removed/freed by the ACK helper; subsequent lookups restart from the queue head, and the implicit-ACK pass uses `TAILQ_FOREACH_SAFE` with its next pointer captured before processing. Analyzer does not model the queue mutation accurately.
- `sctp_indata.c`: `nc` is transferred to `strm->uno_inqueue` when `on_strm_q` is set; `control` is transferred to the socket read queue or callback path. Those are ownership transfers, not lost allocations.
- `user_mbuf.c`: `m_free` copies `m->m_next` to a local before freeing `m`, then returns the saved next mbuf. This is the intended chain-advance contract.

Do not disable the entire `unix.Malloc` checker to silence these reports: it would also hide the remaining route-reference leak candidate. scan-build does not provide a reliable per-line inline suppression mechanism comparable to Cppcheck's `cppcheck-suppress`; file-level exclusion would hide unrelated findings. Keep these reviewed reports visible/documented rather than applying an unsafe broad suppression. Re-run after the code changes and use the remaining report set to confirm the triage.

### Temporary route ownership: remaining potential real leak

In `sctp_lowlevel_chunk_output()`, both IPv4 and IPv6 paths use a stack-local route object when `net == NULL` (`iproute` / `ip6route`), otherwise they use the association's persistent `net->ro`. The normal successful output path explicitly releases a temporary route when `net == NULL` using `RTFREE(ro->ro_rt)` (or the platform's `RO_NHFREE`).

The Clang findings at IPv4 line ~4320 and IPv6 line ~4821 occur on an early return when UDP encapsulation is requested but the global SCTP UDP tunnelling port is zero. This return occurs after route selection/allocation but before the common successful-output cleanup. If the temporary route has a non-NULL `ro_rt`, the reference is not released. The ownership distinction is clear; the leak is conditional on a route reference actually having been acquired. This remains the one potential real library leak to address next. Do not suppress it.

### GNU Hurd integration instrumentation

The GNU Hurd job now compiles the integration runner and server with `SCTP_INTEGRATION_TRACE` in addition to `_GNU_SOURCE` and pthread support. The runner logs each child executable and its arguments, exposing the exact local/remote UDP ports used in each scenario. The IP server logs address family, local UDP encapsulation port, remote UDP encapsulation port, SCTP port and expected loopback peer address. The server enables `SCTP_DEBUG_ALL` for that Hurd-only diagnostic build, sending detailed SCTP input/output diagnostics to the existing stack debug callback. Other platforms retain the normal quiet debug setting.

Relevant commits:
- `f45655b`: enable Hurd-only trace compile flag.
- `5bde72f`: server endpoint/port and SCTP stack tracing.
- `23003fb`: runner child argument/port tracing.

This is diagnostic instrumentation only; it does not change the SCTP test topology or mark the Hurd issue fixed. The next Hurd run must be reviewed for whether INIT packets reach the server's SCTP input path and whether the observed UDP ports match the configured endpoints.

### Windows process management scope

The proposed `CreateProcess` change belongs only inside the runner's `#ifdef _WIN32` implementation. It replaces the Windows `_spawnv(_P_NOWAIT)` / `OpenProcess` sequence and retains the process handle returned by `CreateProcess`. The POSIX `fork` / `execv` / `waitpid` implementation remains unchanged. This process-launcher change has not yet been applied; it is separate from wildcard-vs-loopback SCTP listener binding.

### MinGW-backed Windows Cppcheck setup

The Windows Cppcheck matrix installs MinGW-w64 cross compilers only for Windows models, extracts compiler predefined macros and the actual compiler header search paths, then runs Cppcheck directly against source files. It does not generate or consume compile_commands.json. The next run must confirm whether the previous parser errors disappear.

### Latest workflow validation state

After the Hurd instrumentation, Cppcheck MinGW toolchain change and analyzer-driven source edits, branch head is `23003fb24c2cba1bf194ee0f38516954626da122`. Workflow runs at the last check were pending/queued/in progress; no validation claim is made for these latest changes yet.


### Targeted Clang false-positive suppressions (2026-12-28)

Correction to the preceding note about suppression support: Clang Static Analyzer supports the statement-level __attribute__((suppress)) annotation. The source now uses it only under #ifdef __clang_analyzer__, so normal compiler builds are unaffected.

- sctp_asconf.c: suppress the queue-lookup use-after-free diagnostic at the queue traversal condition. The preceding ACK processing removes the entry, and each lookup starts at the current queue head.
- sctp_indata.c: suppress the two leak diagnostics at the return paths where nc remains owned by the unordered stream queue or control remains owned by the read-queue/callback path.
- user_mbuf.c: suppress the use-after-free diagnostic at the return of the saved m_next pointer; the next pointer is captured before the current mbuf is freed.

These are narrow, source-local annotations, not checker-wide or file-wide exclusions. The unix.Malloc checker remains enabled, so the potential temporary route leak in sctp_output.c remains visible. The two reset-list UAF warnings are expected to be addressed by the prior next-pointer-before-free restructuring; confirm in the next scan-build report.

The earlier statement that scan-build has no reliable per-line suppression mechanism is superseded by this correction. The implementation uses Clang's supported suppression attribute as documented by LLVM.

Latest implementation branch head after these annotations: d30aef9eb4e29d30e6c911edf19bebc3d2a3ed51. The corresponding Cppcheck, scan-build, integration, build and test workflows have started; results are pending. Earlier runs triggered by intermediate commits were cancelled by concurrency and are not validation evidence.


### Branch-head review after scan-build and MinGW Cppcheck runs (2026-12-28)

Implementation branch head at this review: `d30aef9eb4e29d30e6c911edf19bebc3d2a3ed51`. A follow-up guard for the remaining Clang-reported association dereference was committed as `51d38cf03c96e7b30eaf17fad44f674bf2cab0ac`; all affected workflows need a fresh run at that new head.

#### Clang scan-build run 52203072641

The scan-build job successfully intercepted compilation, built the full target set and uploaded its report artifact, but failed its `--status-bugs` gate. The actual report contains four findings:
- `sctp_output.c:4320`: potential leak of temporary IPv4 route reference `iproute.ro_rt`. Still the leading likely real leak.
- `sctp_indata.c:2385` and `2427`: use-after-free reports involving the reset-list pointer `liste`. The recent next-pointer-before-free change did not clear these reports. The analyzer path treats the queue head as potentially aliasing the removed/freed item. This is plausibly a TAILQ modelling false positive, but ownership has not yet been proven sufficiently to suppress. Review the deferred-reset response helper and queue invariants; do not mark resolved.
- `sctp_input.c:5881`: possible null dereference of `stcb` while `net` is non-NULL. The previous defensive guard changed a different, duplicated MTU-update branch at line ~5812 and did not cover this path. A guard was added at the reported branch in commit `51d38cf`; re-run scan-build and tests before accepting it.

The `test_getaddrs.c` dead store and `test_callback_reentrancy.c` data-pointer concern no longer appear in this four-finding report. This supports those test changes, but the full CTest suite still needs a fresh run.

The scan-build report artifact for run 52203072641 contains four HTML path reports and is linked from the Actions run. Do not describe scan-build as clean.

#### Cppcheck run 52203072605

The new MinGW-backed Windows model setup is not yet successful:
- `win64` fails with parser errors in `sctp_indata.c`, `sctp_input.c`, `sctp_timer.c`, plus preprocessor errors in `user_environment.c` and `user_recv_thread.c` because Cppcheck does not currently see the required Windows/MinGW predefined platform macros.
- `unix32` now reaches analysis but reports uninitialized-variable warnings in `sctp_asconf.c:2788-2789` (`p_size`, `addr_ptr`, `addr_size`). These need source-path review; do not suppress without proving the values are initialized on all relevant branches.
- `mips32` was still running at the last check; remaining jobs were queued.
- The MinGW Cppcheck implementation has since been changed to direct source analysis with compiler-provided macros and include paths; validate the new setup on all three Windows models.

Next Cppcheck work: inspect Cppcheck's treatment of compile-database compiler built-ins, supply the minimal actual MinGW predefined macros without substituting Linux headers, then classify the unix32 uninitialized warnings. Re-check all three Windows models before treating the matrix as valid.

#### Integration and build run 52203072635/52203072687

- CMake build compatibility: OpenIndiana, FreeBSD, DragonFlyBSD, Debian Forky, Windows MSVC/NMake/MinGW and the Apple SDK watchOS job had passed at the last check. Ubuntu, macOS, NetBSD, OpenBSD, GNU Hurd and Raspberry Pi jobs were still running or queued. QNX was skipped by design.
- Switch build job passed; the separate Switch execution job must be checked independently for its 35-invocation result.
- Local integration: Ubuntu, Debian, FreeBSD, OpenBSD, DragonFlyBSD and Raspberry Pi ARMv7 passed. GNU Hurd failed again: package installation first encountered stale Ubuntu mirror 404s (the setup step refreshed/retried), then the local CTest integration suite timed out at 250 seconds. The new traces list the scenarios and endpoint ports but did not yet expose successful server-side SCTP receive/association progress. Windows MSVC and MinGW were still running; OpenIndiana and NetBSD were still running; macOS was queued.
- CMake tests, Autotools, Meson build and Cppcheck were queued/in progress at last observation. ABI passed. CIFuzz was still running.
- QNX remains deliberately disabled in both build and test workflows pending the persistent external cache plan. The previously observed 34/34 QNX CTest pass is historical validation, not a result from this latest run.

#### Immediate next actions

1. Re-run the affected workflows at commit `51d38cf` and verify the new `stcb` guard.
2. Review the two remaining `sctp_indata.c` reset-list UAF traces and prove whether the queue pointer can alias the freed item; only then suppress or restructure.
3. Fix the temporary route-reference leak on the early UDP-encapsulation return in both IPv4 and IPv6 output paths.
4. Fix the MinGW Cppcheck preprocessor/parser setup and inspect the three unix32 uninitialized-variable reports.
5. Diagnose GNU Hurd's missing server-side receive evidence; the current trace confirms scenario/port selection but not packet reception.
6. Resolve Windows integration process management with `CreateProcess`, separately from any wildcard-listener experiment.
7. Complete the independent Switch test job verification and close the remaining platform matrix runs.
8. Keep QNX disabled until the persistent R2 cache design is implemented and validated.
9. After the above stabilizes, reconcile the base-branch script/workflow inventory and define the final 0.9.6.0 release gate.

### Upstream-aligned CMake build/install matrix and removal of compilation databases (2026-12-28)

The user requested exact alignment with upstream master's CMake build/install matrix and asked not to retain compilation-database use because libtorrent's Cppcheck workflow does not use it.

#### Main CMake matrix now matches upstream

The build job in .github/workflows/build-with-cmake.yml now has these independent axes:
- Platforms: ubuntu-latest, macos-15-intel, windows-latest.
- cmake_build_type: Debug, RelWithDebInfo.
- sctp_debug: ON, OFF.
- sctp_invariants: ON, OFF.
- sctp_inet6: ON, OFF.
- sctp_inet: ON, OFF.

This is exactly 3 × 2 × 2 × 2 × 2 × 2 = 96 configurations. Each configures, builds and invokes the CMake install target. Unlike the earlier fork matrix, sctp_debug is independent of build type; all four boolean feature axes are fully crossed. The existing platform-specific six-configuration build matrices remain additional platform coverage and are not a substitute for the primary 96-job matrix.

Implementation commit: e0204c9705491078c17d1b8f60058d4a4dd66e9e (subsequently corrected the install build-type expression in 98a1c2e0fc375062e88eb4cefada3ce882d0585e).

#### Compilation database removed from the project workflows

No workflow or shell helper now explicitly enables or consumes CMake's compile_commands.json. Removed CMAKE_EXPORT_COMPILE_COMMANDS=ON from:
- .github/workflows/build-with-cmake.yml
- .github/scripts/cmake-feature-matrix.sh
- .github/workflows/scan-build.yml
- .github/scripts/build-devkitpro.sh
- .github/workflows/cppcheck.yml (the compile-database approach was replaced entirely).

Cppcheck now performs direct source analysis for all six models. The Windows models install MinGW-w64 only when needed, extract predefined macros using the selected compiler, obtain its real system include search paths using -E -v, and pass those to Cppcheck with the matching win32A, win32W, or win64 data model. No CMake cross-configuration or compilation database is involved. The first validation run is still required; this is a workflow design change, not yet evidence that all Windows parser errors are resolved.
The main CMake matrix retains the CMake install target for all 96 configurations. The other platform-specific CMake jobs retain their existing build-only role unless explicitly configured otherwise.

#### Pull-request trigger behaviour for upstream PR #782

At the time checked, upstream sctplab/usrsctp PR #782 is open with base master and head jasminsehic/usrsctp:release/0.9.6.0-candidate-upstream.

Workflow triggers split into two groups:
- General build/test workflows use push on all branches and pull_request targeting all branches. A push to the RC head branch triggers their push runs.
- Cppcheck, scan-build, ABI and CIFuzz restrict push branches to master and ci/separate-build-test-workflows, and restrict pull_request base branches to master. A push to the RC head branch does not independently trigger these workflows by its push filter. However, because the RC branch is the head of an open PR targeting master, the push updates the PR and generates a pull_request synchronize event; those workflows are therefore eligible to run against the PR merge commit.

This assumes PR #782 remains open and continues targeting master when the RC branch is updated. If the PR is closed or retargeted, the restricted workflows will not run from a push to the RC branch alone. The workflow files are part of the PR head and are evaluated for the PR run; no manual workflow dispatch is required for the normal synchronize event.

Latest implementation branch changes for this work:
- e0204c9: upstream-aligned 96-axis CMake matrix.
- ab66115: remove compile database generation from feature-matrix helper.
- f52382a: replace Cppcheck compile database with direct MinGW/native source analysis.
- 36a81cd: remove compile database generation from scan-build.
- 3ec8c99: remove compile database generation from Switch helper.
- 98a1c2e: correct CMake install matrix build-type reference.
- 45c5147, 89b7750, c5e6e53, d901c92: refine direct Cppcheck setup and MinGW include-path handling.

Validation remains pending for the final matrix and Cppcheck workflow changes. Do not claim the 96 configurations or new Cppcheck Windows models passed until their branch-head Actions runs complete.


### Workflow trigger alignment with libtorrent RC_2_1 (2026-12-28)

The workflow triggers on `ci/separate-build-test-workflows` were aligned with the presubmit/postsubmit model used by libtorrent `RC_2_1`.

- General build/test workflows (CMake build/install, CMake tests, Autotools build, Meson build, local integration, Clang scan-build) now run on pushes to `master` and `release/**`, and on pull requests targeting any base branch. `workflow_dispatch` remains available.
- Cppcheck follows libtorrent's distinct trigger policy: pushes to `master` and `release/**`; pull requests use a path filter, with no base-branch restriction. The usrsctp paths cover `usrsctplib/**`, `programs/**`, Cppcheck workflow/config/suppressions, and the CMake, Autotools and Meson build definitions that can affect compilation. Manual dispatch remains.
- ABI is now pull-request-only against `master`, plus manual dispatch. This is adapted to usrsctp's current upstream PR target; libtorrent's ABI workflow is PR-only against `RC_2_1` because its stable ABI baseline is attached to that release branch.
- CIFuzz is now pull-request-only plus manual dispatch. The weekly schedule and push trigger were removed, matching libtorrent's PR-only CIFuzz policy.
- Pushes to arbitrary feature/implementation branches no longer automatically run the full workflow set. Use manual dispatch for branch-local validation; PRs still receive the relevant checks.
- The current upstream PR #782 targets `sctplab/usrsctp:master`; therefore its pull-request event is eligible for all PR workflows, including ABI. Cppcheck runs only when the changed-file list matches its configured source/build paths.

Implementation branch: `ci/separate-build-test-workflows`. Workflow trigger changes were committed as separate file updates on 2026-12-28. No public PR comments or reviews were created.

Operational note: GitHub path-filtered workflows can be skipped when no paths match. If Cppcheck is configured as a required branch-protection check, confirm that the repository's required-check policy does not leave a skipped Cppcheck workflow blocking unrelated PRs. This is the same trade-off present in libtorrent's path-filter strategy.


Trigger implementation follow-up: the CIFuzz job-level conditions that still mentioned push and schedule events were removed after the workflow-level triggers were changed to PR/manual only. This prevents stale, unreachable event logic from obscuring the actual policy. The implementation branch contains the final cleanup at `d074fdaf74d42f2b6d4e9ad132053a3c1f047386`.


### Cppcheck Unix address-family configuration correction (2026-12-28)

The Unix Cppcheck matrix initially omitted `INET` and `INET6` from its explicit preprocessor definitions. The normal CMake userspace build enables both by default (`sctp_inet=1`, `sctp_inet6=1`), so the static-analysis configuration did not match the actual Linux build configuration.

- Updated the `unix32`, `unix64`, and `mips32` Cppcheck matrix definitions to include `-DINET -DINET6`.
- No production source change or broad suppression was made at this stage. Reassess the three `sctp_asconf.c` uninitialized-variable diagnostics after the corrected configuration runs; only add defensive initialization/guarding if they persist, and only consider a narrow suppression if the corrected analysis still demonstrably cannot follow the switch.
- Implementation commit: `6af36b1a77dd90dfbd5e570417d05e0750f6f610` (`Align Unix Cppcheck address-family defines`).
- The new PR #64 Cppcheck run is `52211070278`; all six platform jobs (unix32, unix64, mips32, win32A, win32W, win64) must complete before the matrix is considered validated.
- The earlier run `52209500547` had unix32 fail with the three diagnostics in `sctp_asconf.c`; at the last check, win32A was still running and the other four jobs were queued. Those results belong to the old, mismatched configuration and should not be treated as final matrix validation.


Cppcheck configuration follow-up: a verification read-back caught that the first workflow edit had changed only the first matching Unix definition (unix64), not unix32 and mips32. The follow-up commit `9bc1120a7615e1c4b76a0c254ecfede5dbb8b887` updates the remaining two entries. The intended final state is now all three Unix models explicitly defining both `INET` and `INET6`. The initial validation run `52211070278` was superseded/cancelled by the subsequent PR synchronize event; use the new Cppcheck run for commit `9bc1120a7615e1c4b76a0c254ecfede5dbb8b887` as the validation run.


### Remaining static-analysis issues from PR #64 validation (2026-12-28)

The corrected Unix Cppcheck configuration exposed/isolated the remaining Windows-model diagnostics, while the separate Clang scan-build job continues to report four unresolved findings. These are tracked as follow-up work; none should be treated as fixed or dismissed until reproduced against the current source and investigated.

#### Cppcheck: Windows 32-bit models

**Evidence:** [run 52211143566](https://github.com/jasminsehic/usrsctp/actions/runs/52211143566), jobs [win32A 161455120342](https://github.com/jasminsehic/usrsctp/actions/runs/52211143566/job/161455120342) and [win32W 161455120799](https://github.com/jasminsehic/usrsctp/actions/runs/52211143566/job/161455120799). The win32A job analysed 62/62 files and exited 1 because Cppcheck reported findings; this was an analysis-gate failure, not a Windows compile or test failure.

Outstanding diagnostics:

- `usrsctplib/netinet/sctp_asconf.c:2788-2789`: `p_size`, `addr_ptr` and `addr_size` reported as uninitialised. The likely cause is incomplete `INET`/`INET6` feature definitions in the Windows Cppcheck model, analogous to the Unix configuration issue already corrected. Verify the effective predefined macros and rerun before changing production code.
- `programs/http_client_upcall.c:135` and `programs/tsctp_upcall.c:266,275`: `%zd` format diagnostics; Cppcheck infers the corresponding arguments as signed `int`, while `%zd` requires `ssize_t`. Inspect the actual declarations and Windows compiler types. Correct a genuine format/type mismatch; do not suppress without proving the types are compatible.
- `programs/test_blocking_receive_abandonment.c:403`, `programs/test_close_race.c:422`, `programs/test_forward_tsn_callback_race.c:401` and `programs/test_partial_delivery_race.c:324`: `setvbuf()` mode reported invalid because MinGW's `_IONBF` is modelled as value 4 while Cppcheck expects 0–2. Verify the MinGW headers/runtime definition and determine whether this is only a Cppcheck platform-model mismatch. Avoid changing valid platform code just to satisfy an incorrect model.
- MinGW system header `winnt.h`: redundant self-assignment diagnostic. This is a third-party header finding; first confirm whether it is inside the analysed project scope and whether the configured system include handling can exclude system-header diagnostics without hiding project findings.

The win32W job showed the same classes of findings. Compare both models after any configuration correction; do not assume win32A and win32W are identical without checking their full logs.

#### Clang scan-build: unresolved findings

**Evidence:** [run 52211143438](https://github.com/jasminsehic/usrsctp/actions/runs/52211143438), [scan-build job 161455223790](https://github.com/jasminsehic/usrsctp/actions/runs/52211143438/job/161455223790). The job failed because scan-build was run with `--status-bugs` and reported:

- `usrsctplib/netinet/sctp_indata.c:2385` and `:2427`: possible use-after-free while accessing `liste->tsn` during reset-list processing. Trace the list lifetime and confirm that the next node is saved before freeing the current node on every relevant path.
- `usrsctplib/netinet/sctp_output.c:4320` and `:4821`: possible route leaks. Trace temporary IPv4/IPv6 route ownership and all early-return paths, distinguishing temporary routes from persistent `net->ro_rt` ownership. Do not suppress these findings until ownership and cleanup are proven.

#### Action order / acceptance criteria

1. Correct or explicitly model the missing Windows address-family feature definitions for both 32-bit Cppcheck models, then rerun the complete Cppcheck matrix.
2. Resolve the two `%zd` format findings from actual declarations and compiler type semantics.
3. Validate the MinGW `_IONBF` value against the real toolchain; use only a narrowly scoped platform-model adjustment if Cppcheck's model is demonstrably wrong.
4. Exclude or narrowly handle the MinGW system-header self-assignment only if it is confirmed to be outside project code.
5. Investigate and fix the scan-build reset-list lifetime and route-cleanup findings; retain `--status-bugs` so genuine findings continue to fail the gate.
6. Rerun Cppcheck and scan-build on the same final source revision. Close each item only with clean logs or a documented, evidence-backed false-positive determination.

No Windows Cppcheck fixes, production-code changes, or scan-build suppressions are recorded as completed by this entry. The Unix `INET`/`INET6` correction is separately recorded above.


### Windows MSVC local integration-test failure (2026-12-28)

**Evidence:** [workflow run 52211143472](https://github.com/jasminsehic/usrsctp/actions/runs/52211143472), Windows MSVC x64 job [161455124622](https://github.com/jasminsehic/usrsctp/actions/runs/52211143472/job/161455124622). CMake configuration and compilation succeeded. CTest test `test_integration_clients` then timed out after 1,200 seconds.

Two independent Windows-specific defects are visible:

1. **Process-handle misuse in `programs/test_integration_runner.c:start_child()`.** The code calls `_spawnv(_P_NOWAIT, ...)`, stores its `intptr_t` return in a variable named `process_id`, truncates it to `DWORD`, then passes that value to `OpenProcess()`. Microsoft documents that asynchronous `_spawnv` returns a process **handle**, not a process ID ([Microsoft documentation](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/spawnv-wspawnv?view=msvc-180)). The returned handle should be retained directly as `HANDLE`; it must not be truncated and passed to `OpenProcess`. This explains the repeated `OpenProcess failed ... (error 87 / ERROR_INVALID_PARAMETER)` diagnostics. It also means the runner cannot wait on or terminate children correctly. Fix this in the Windows-only process harness and ensure failure paths close/terminate any already-started child.
2. **IP SCTP binds reject loopback addresses.** The IP-mode server reports `IPv4 usrsctp_bind: address not available` and `IPv6 usrsctp_bind: address not available`; it never prints `READY IP`. The AF_CONN scenario does reach `READY AF_CONN`, so the server executable starts and the AF_CONN transport path can initialise. The IP server attempts to bind its usrsctp socket to `127.0.0.1` or `::1`, but the userspace SCTP stack does not accept those addresses as local. This is a separate issue from the process-handle bug. Investigate how Windows local interface addresses are discovered/registered in the userspace stack and whether loopback is present in its local-address/VRF list. Do not replace loopback with wildcard binding until the intended bind semantics and address registration are understood.

The process-handle defect is confirmed directly by the source and Microsoft CRT contract. The underlying reason the Windows usrsctp stack rejects loopback addresses is not yet confirmed; the bind error is established, but further diagnostics/source tracing are required.

**Action:** Fix the process-handle ownership first (use the `_spawnv` handle directly, with correct `intptr_t`/HANDLE conversion and lifecycle), then rerun MSVC x64/x86. Separately diagnose and correct Windows local-address registration so the IPv4 and IPv6 IP-mode scenarios can bind and reach `READY IP`. Keep MinGW validation in the matrix as an independent implementation check. Do not mark the Windows integration job as passing until both issues are resolved and all 13 scenarios complete.

## Windows process harness and Cppcheck follow-up (2026-12-28)

### Windows integration runner

The earlier proposed fix to retain the _spawnv(_P_NOWAIT) process handle was superseded by the intended CreateProcess approach. Inspection of the PR #64 head showed the runner still used _spawnv, truncated its returned handle to a DWORD, and called OpenProcess; therefore the previous Windows MSVC and MinGW integration failures were still expected.

Updated programs/test_integration_runner.c on ci/separate-build-test-workflows:
- Replace the _spawnv/PID-conversion/OpenProcess sequence with CreateProcessA.
- Retain PROCESS_INFORMATION.hProcess as the child handle, close the thread handle, and retain the process ID only as metadata.
- Construct a mutable command line with Windows CRT-compatible argument quoting, including escaped quotes and trailing backslashes.
- Keep the existing wait, exit-code, and termination lifecycle operating on the process handle.

Commits:
- 2aef41edd50918fbf3fdbb3fa17b73d8f4885f5d — initial CreateProcessA conversion.
- 22b3288dddf8123ce23c624d29a2b81f391ce531 — correct backslash escaping before quoted arguments and use the documented command-line buffer limit.

Source: https://github.com/jasminsehic/usrsctp/blob/ci/separate-build-test-workflows/programs/test_integration_runner.c.

This removes the confirmed OpenProcess error-87 defect. It does not resolve the separate Windows IP-mode usrsctp_bind failures for 127.0.0.1 and ::1; those still require local-address registration investigation. The new CreateProcess implementation must be validated by the MSVC x64/x86 and MinGW x64/x86 integration jobs, and all 13 scenarios must pass before closure.

### Windows Cppcheck x64 findings

Run 52211143566, job https://github.com/jasminsehic/usrsctp/actions/runs/52211143566/job/161455120887?pr=64, reported:
- Four invalidFunctionArg findings at setvbuf(..., _IONBF, ...) in test_blocking_receive_abandonment.c, test_close_race.c, test_forward_tsn_callback_race.c, and test_partial_delivery_race.c. These are the same MinGW _IONBF value/model mismatch already observed in win32A and win32W.
- Eight legacyUninitvar findings in MinGW x64 GCC intrinsic headers (xmmintrin.h, emmintrin.h, avxintrin.h, and avx512fintrin.h), not in project source.

The win64 job did not report the earlier sctp_asconf.c conditional-address-family warnings or the %zd format warnings. Treat the intrinsic-header findings as toolchain-header noise and the _IONBF findings as a Cppcheck model mismatch; use narrow, path/file-specific suppression or a better Cppcheck model only after confirming the exact compiler definitions. Do not suppress broad project-source checks.

The separate MinGW integration job https://github.com/jasminsehic/usrsctp/actions/runs/52211143472/job/161455124650?pr=64 also failed with the old OpenProcess failed ... (error 87) diagnostics and timed out. It predates the CreateProcess commits above and therefore does not validate the fix.

Follow-up correction: the CreateProcess implementation's diagnostic strings were corrected to use normal newline escapes in commit a96b2123d984d38404179ec9260af36bcc536546. This is the current runner commit; it contains CreateProcessA and no remaining _spawnv or OpenProcess references. The PR-triggered validation is pending and has not yet demonstrated a passing Windows build or integration run.


### GNU Hurd UDP-encapsulation diagnostics and Windows process-runner validation (2026-12-28)

#### Windows process runner

The PR #64 head now contains the agreed Windows `CreateProcessA` implementation in `programs/test_integration_runner.c`. It builds a Windows CRT-compatible command line, retains `PROCESS_INFORMATION.hProcess`, closes the primary thread handle, and uses the process handle for waiting, exit-code collection and termination. The old `_spawnv(_P_NOWAIT)` / PID truncation / `OpenProcess` sequence is absent.

- The implementation was already present at commit `a96b2123d984d38404179ec9260af36bcc536546` (`Fix Windows process launch diagnostics`).
- The earlier MSVC and MinGW failure at run `52211143472` predates this implementation and is not evidence against it.
- At the time of this register entry, PR #64 head was `2b69e5f688ef6f1fc821ca8d66485ca114e51ef7`. Subsequent Windows validation must be checked against the latest PR head before considering the process-runner correction validated.
- The separate `EADDRNOTAVAIL` loopback bind issue remains unconfirmed and must be reassessed using the new run. Do not change bind addresses or stack address-registration behaviour without evidence.

#### GNU Hurd integration diagnostics

The GNU Hurd integration job already builds with `-DSCTP_INTEGRATION_TRACE`. Added targeted, trace-gated instrumentation without changing socket or SCTP behaviour:

- `recv_thread_init()`: direct trace messages for IPv4/IPv6 UDP socket creation, packet-info socket-option setup, receive-timeout setup, bind failures, and successful socket binds. These messages are emitted during `usrsctp_init()`, before the test server enables SCTP debug logging.
- IPv4 and IPv6 UDP receive threads: log thread startup, non-transient `recvmsg()` errors, received datagram length, source address/port, message flags, control-message length, and the destination address metadata populated from ancillary data.
- UDP output in `user_socket.c`: log destination address/port, iovec count, send result/byte count and errno result for IPv4 and IPv6 UDP-encapsulated sends.
- Transient `EAGAIN` and `EINTR` receive results are not logged, avoiding a periodic-timeout log flood.
- All additional output is behind `SCTP_INTEGRATION_TRACE`; normal builds retain no additional diagnostic output.

Implementation commits on `ci/separate-build-test-workflows`:
- `cd38f50acfa4dd5fe6f3b74bf03346b665e7c8e6` — add UDP receive/send tracing.
- `dd10b8bb41741c4af3a4158e6ddaf2b9ed50536d` — expose UDP receive-socket setup failures before debug initialisation.
- `2b69e5f688ef6f1fc821ca8d66485ca114e51ef7` — log destination ancillary metadata.

The diagnostic work was extended after the initial PR validation event to add explicit UDP receive-thread creation failure messages. Final implementation head before the Cppcheck cleanup: `85cae4f79a952768b3da6c17f1976238c065a4e6`. The earlier validation run [52216544446](https://github.com/jasminsehic/usrsctp/actions/runs/52216544446) targeted the immediately preceding commit `2b69e5f688ef6f1fc821ca8d66485ca114e51ef7` and is superseded; final-head validation is now queued as [SCTP integration tests run 52216624413](https://github.com/jasminsehic/usrsctp/actions/runs/52216624413), alongside the other PR checks. No GNU Hurd diagnostic result is available yet.

The diagnostics are intended to distinguish:
1. UDP receive-socket initialisation failure (socket, packet-info option, timeout, bind or thread creation);
2. sender failure or wrong destination/port;
3. datagrams not reaching `recvmsg()`;
4. successful datagram delivery with missing/incorrect destination ancillary metadata; and
5. successful receive metadata followed by SCTP input-processing failure.

No GNU Hurd root cause has been established and no functional workaround has been applied. Reassess from the next Hurd log before changing production behaviour.


### Cppcheck compatibility header and suppressions cleanup

- Removed `.github/cppcheck/compat.h`. Its only definition was a fallback for `timercmp`, which is not referenced by the analysed usrsctp source. The Unix Cppcheck workflow no longer injects this header or watches the now-removed directory.
- Moved the five source-specific `uninitvar` suppressions from `.cppcheck-suppressions` to inline `// cppcheck-suppress` annotations beside the affected uses in `sctp_asconf.c`, `sctputil.c` and `user_socket.c`. Each annotation includes the reason.
- Retained `.cppcheck-suppressions` for the four Win32 `internalAstError` file-level suppressions caused by Cppcheck 2.13's BSD queue-macro parsing limitations. Those files remain covered by the Unix scan.
- The workflow already enabled `--inline-suppr`; no change to Cppcheck's suppression mode was needed.
- Implementation commit: `26b236603c17c13158902ce1bd3e351821a810cc` (`Move Cppcheck suppressions inline`). PR #64 now points to this commit; Cppcheck must be rerun on this head to validate the cleanup.


### Cppcheck and Clang scan-build follow-up (2026-12-28)

Implementation on `ci/separate-build-test-workflows`:

- Commit `57f1afe44e41c254e162b0a2e0da66d6a7c6fe78` introduced the static-analysis fixes; commit `c14b94934d4779c790f1428e0c2e7b569c1af332` refined the Cppcheck suppressions and formatting. The latter is the current PR #64 head.
- Windows Cppcheck models `win32A`, `win32W` and `win64` now define `INET` and `INET6`, matching the default CMake configuration. Removed the previous inline `uninitvar` suppressions from `sctp_asconf.c` and `sctputil.c`; the rerun must demonstrate that the corrected feature model resolves these warnings.
- Kept the `_IONBF` handling narrowly inline at the four affected test calls. MinGW defines `_IONBF` as 4; this is a valid MinGW CRT value, while Cppcheck's generic `setvbuf` model only accepts 0 through 2.
- The three 32-bit MinGW `%zd` warnings are typedef-model false positives: the corresponding arguments are `ssize_t`, which is the signed counterpart of 32-bit `size_t` and resolves to `int` in this model. Added line-specific inline suppressions with that explanation; no format strings or argument types were changed.
- Added path-specific Cppcheck suppressions for false positives in MinGW compiler intrinsic headers (`xmmintrin.h`, `emmintrin.h`, `avxintrin.h`, `avx512fintrin.h`) and the MinGW SDK `winnt.h` self-assignment. These do not suppress project source findings.
- Retained the separate `localtime_s` inline suppression in `user_socket.c`, because Cppcheck does not model its Win32 output-parameter semantics correctly. The four Win32 BSD queue-macro `internalAstError` suppressions remain in `.cppcheck-suppressions`.

Clang scan-build changes:

- In `sctp_indata.c`, capture the next reset-list entry with `TAILQ_NEXT` before removing/freeing the current entry, then compare pending-reply TSNs against the saved next entry. This avoids using the current list pointer after it has been freed.- In `sctp_output.c`, added a temporary-route cleanup helper and release locally owned IPv4/IPv6 routes on early exits after route selection (source-selection failure, disabled UDP encapsulation port, IPv6 scope-recovery failure, and output-header allocation failure). Cleanup is guarded by `net == NULL`; persistent `net->ro` routes are not freed.
- The analyzer gate remains `scan-build --status-bugs`; no blanket Clang suppressions were added.

Validation:
- The previous Cppcheck matrix run [52217964417](https://github.com/jasminsehic/usrsctp/actions/runs/52217964417) and Clang scan-build run [52217964586](https://github.com/jasminsehic/usrsctp/actions/runs/52217964586) were cancelled when the branch advanced.
- Final-head Cppcheck run [52218950815](https://github.com/jasminsehic/usrsctp/actions/runs/52218950815) and Clang scan-build run [52218950820](https://github.com/jasminsehic/usrsctp/actions/runs/52218950820) were queued. No results are recorded yet.
- Reassess all findings from these final-head logs. In particular, confirm the Windows feature defines eliminate the `sctp_asconf.c`/`sctputil.c` false positives, that the path-specific MinGW suppressions match only third-party headers, and that scan-build no longer reports the reset-list use-after-free or temporary-route leaks.


### Integration trace portability and reset-list lifetime follow-up (2026-12-28)

Implementation on `ci/separate-build-test-workflows`:

- Commit `cc1e93e0653d6335f284127c68bc97b8017aa332` replaces the four trace-only `inet_ntop()` calls in `user_recv_thread.c` with direct formatting of the address bytes. IPv4 is logged in dotted-decimal form; IPv6 is logged as eight hexadecimal groups. This avoids dependence on feature-test macros and libc declarations for `inet_ntop()` under strict C99. Removed the now-unneeded `arpa/inet.h` include. Runtime socket behaviour is unchanged; the formatting remains inside the existing `SCTP_INTEGRATION_TRACE` blocks.
- Commit `4b90779f0a13de9914f130f6cd68727fff46bae3` makes reset-list traversal explicit in `sctp_indata.c`: initialise the current entry from `TAILQ_FIRST`, save its next entry before processing/removal/free, and advance to that saved pointer after processing. The loop no longer re-reads the queue head after freeing the prior entry.
- Ownership check: `sctp_send_deferred_reset_response()` reads the reset entry's sequence number to construct the response and does not free or retain the entry. The caller removes the entry, calls the response helper, and frees it. The next queue entry remains separately linked and live. This supports retaining caller ownership and freeing the current entry after the response helper returns.
- The pending-reply comparison continues to use the saved next entry's TSN; no access to the freed current entry is required after `SCTP_FREE(liste, ...)`.

Validation:
- These changes are committed to the PR branch, but no CI result has yet validated the trace portability fix or confirmed that Clang scan-build no longer reports the reset-list warning. Recheck the CMake, Autotools and scan-build jobs on the new PR head before treating either issue as closed.


### Integration trace logging build regression (2026-12-28)

- The five failed jobs from workflow runs [52221766904](https://github.com/jasminsehic/usrsctp/actions/runs/52221766904), [52221766815](https://github.com/jasminsehic/usrsctp/actions/runs/52221766815), and [52221766783](https://github.com/jasminsehic/usrsctp/actions/runs/52221766783) all had the same compile failure in `usrsctplib/user_recv_thread.c`: four local `address` pointers were declared even when `SCTP_INTEGRATION_LOG` expands to a no-op because `SCTP_INTEGRATION_TRACE` is disabled. Strict `-Werror=unused-variable` builds failed on Linux, OpenBSD and Windows; CIFuzz's instrumented library build failed for the same reason. The scan-build job also stopped at compilation, so its `No bugs found` line is not a completed analysis result.
- Fixed in commit `71bef2afb4e2b8208fd613c8229990fb7d333518` on `ci/separate-build-test-workflows`: the four address-formatting blocks are now conditionally compiled only when `SCTP_INTEGRATION_TRACE` is enabled. This retains diagnostic output in trace-enabled integration builds and removes unused locals in ordinary builds. No protocol or socket behaviour changes.
- Validation is pending on this fix. Recheck scan-build, CMake across Linux/OpenBSD/Windows and CIFuzz before closing the regression.


### Follow-up fixes for trace-disabled and Windows builds (2026-12-28)

The previous register entry's description of the trace-local fix was inaccurate: the declarations were already inside source-level trace guards, but the logging macro could still expand to a no-op in some build configurations. The durable fix removes the four local pointer variables and passes byte-access expressions directly as logging arguments. When logging compiles out, those arguments are discarded and no unused locals remain.

- Implementation commit `ebddc7a99afc3d4677e7e1c97b2d354dc74fbea1` updates `usrsctplib/user_recv_thread.c` accordingly. IPv4/IPv6 source and destination diagnostic formatting is retained when tracing is active.
- Windows MinGW job `161493572619` exposed a separate typo in `programs/test_integration_runner.c`: the command-line terminator was written as the multi-character constant `'\\\\0'` rather than the null character `'\\0'`. Fixed in implementation commit `895369b82c49731d2b0fdf8917c4d08e734f767b`.
- These are compile-only corrections. No integration-test scenario, protocol behaviour, or process-launch design was intentionally changed.
- All fixes are committed to `ci/separate-build-test-workflows`; CI validation on the resulting head is still pending.

### PR #64 CI workflow cleanup and current validation queue (2026-12-28)

Implementation branch: `ci/separate-build-test-workflows`. Latest inspected PR #64 head: `1249f8028aef72ce83a0fffa79eb18be25e3971e`. Register updated separately on `ci-register`; do not move this file onto the implementation branch.

Recent implementation work since the previous register entry:

- **Windows integration address enumeration:** added `IF_TYPE_SOFTWARE_LOOPBACK` to both IPv4 and IPv6 adapter filters in `usrsctplib/netinet/sctp_bsd_addr.c`. This is intended to make loopback addresses available to the Windows IP-mode integration scenarios. It is not yet validated; MSVC x64/x86 and MinGW x64/x86 integration results must be checked before closing the issue.
- **Cppcheck MinGW headers:** added narrowly path-scoped suppressions for GCC 13 MinGW x86/x64 intrinsic-header diagnostics. These must be checked against the latest Cppcheck output to ensure no project-source findings are hidden.
- **Autotools workflow simplification:** inlined the platform bootstrap/configure/build shell commands into `.github/workflows/build-autotools.yml` and removed the one-use `.github/scripts/build-autotools.sh`. Confirm no references remain and validate the complete Autotools matrix.
- **GNU Hurd integration:** removed the Hurd job from `.github/workflows/test-integration.yml` after packet-info socket-option setup failures prevented UDP-encapsulated IPv4/IPv6 receive tests. Hurd remains in build and ordinary CMake test coverage. This is a scoped integration-coverage exception, not a claim that Hurd is unsupported.
- **macOS CMake installation:** added `.github/scripts/install-cmake-macos.sh`, which downloads Kitware's pinned CMake 4.5.2 universal macOS archive, verifies its SHA-256, checks for both x86_64 and arm64 slices, and adds the extracted CMake binary directory to `GITHUB_PATH`. Wired it into the macOS build, CMake test and integration jobs; removed CMake from the MacPorts build parameter list, retaining `gmake`. This is intended to work independent of whether the runner label resolves to Intel or Apple Silicon. Actual runner execution is still required to validate archive layout, checksum and PATH behaviour. Meson remains installed in an isolated Python virtual environment; Ninja remains runner-provided.
- The earlier Apple SDK, MSVC process-runner, Cppcheck and scan-build work remains subject to final-head validation; see the preceding entries.

#### Current branch-head Actions evidence

For head `1249f8028aef72ce83a0fffa79eb18be25e3971e`, the PR event created:

| Workflow | Run | State at register update |
|---|---:|---|
| Cppcheck | [52238971994](https://github.com/jasminsehic/usrsctp/actions/runs/52238971994) | queued |
| CMake build | [52238972029](https://github.com/jasminsehic/usrsctp/actions/runs/52238972029) | queued |
| Clang scan-build | [52238972036](https://github.com/jasminsehic/usrsctp/actions/runs/52238972036) | in progress |
| Autotools build | [52238972060](https://github.com/jasminsehic/usrsctp/actions/runs/52238972060) | queued |
| CMake tests | [52238972073](https://github.com/jasminsehic/usrsctp/actions/runs/52238972073) | queued |
| Meson build | [52238972081](https://github.com/jasminsehic/usrsctp/actions/runs/52238972081) | queued |
| SCTP integration tests | [52238972101](https://github.com/jasminsehic/usrsctp/actions/runs/52238972101) | queued |
| CIFuzz | [52238972106](https://github.com/jasminsehic/usrsctp/actions/runs/52238972106) | queued |

These are the relevant final-head runs at the time of this update. No workflow result is yet sufficient to close the outstanding validation items. Re-fetch run/job status before deciding the next code change; avoid changing the branch while these checks are still running unless a clear blocker requires it.

#### Immediate next actions

1. **Let the current head finish and triage failures by evidence.** Start with scan-build and Cppcheck, then the Windows integration jobs and the rest of the build/test matrix. Distinguish runner/infrastructure failures from source failures.
2. **Confirm Windows integration end-to-end:** MSVC x64 and x86, plus MinGW x64 and x86 where configured. The process runner must launch/wait/terminate children correctly, loopback must be registered, and all 13 scenarios must complete. Do not close on compile success alone.
3. **Validate macOS on an available runner:** confirm the Kitware archive download/checksum/extraction and CMake version on the selected runner architecture. The same universal archive is intended to support `macos-15-intel`, `macos-15`, `macos-latest` and newer Xcode-hosted macOS images; do not claim compatibility with every image until exercised.
4. **Validate Cppcheck suppressions and Clang scan-build fixes** against their current-head logs. Keep `--status-bugs`; no broad suppression.
5. **Review the Hurd coverage exception and all remaining skipped/conditional jobs** against the register's coverage goals. Keep Hurd build/CTest coverage; only restore UDP integration if packet-info support or a correct implementation path is demonstrated.
6. Once the branch-head matrix is green or each remaining exception is documented and accepted, perform a final workflow/trigger/coverage audit, then prepare the PR for review/merge. Do not merge or post public PR communication without explicit user approval.

**Current task position:** implementation is in final integration/validation, not yet complete. The immediate task is to validate PR #64 head `1249f802` and resolve any remaining genuine failures. The register's earlier static-analysis and Windows findings are not closed merely because fixes have been committed.