# usrsctp 0.9.6.0 Release Candidate: CI Design and Progress Register

**Status:** Living design and delivery register  
**Branch:** `ci-register` (created from `jasminsehic/usrsctp:master`)  
**Scope:** CI/build/test improvements required to make the 0.9.6.0 release candidate dependable and to preserve the project's supported build environments.  
**Last consolidated:** 2026-12-27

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
| Meson | Separate build-system path; the live definition registers `test_getaddrs` only. The current workflow configures and compiles Meson but does not invoke `meson test`. | Keep Meson as build-system compatibility. Do not claim loop smoke or API test execution unless a Meson test command is added. |
| NMake | Native Windows build; its `test` target runs `ekr_loop` and `ekr_loop_upcall`. | Preserve as a distinct Windows build/test path; state clearly that this is smoke coverage. |
| MSVC CMake | Currently limited to two smoke tests by design. | Keep the limitation explicit; do not describe it as full regression coverage. |
| MinGW CMake | Has expanded test coverage/matrix work underway. | Audit and document actual runnable tests and platform limitations; target broad CTest coverage where supported. |
| Switch/devkitPro | `build-devkitpro.sh` handles the platform-specific cross-compilation/test preparation. | Retain as a platform-specific helper; call it from the platform-test workflow rather than making it a general build orchestrator. |
| QNX | Dedicated QNX 8.0 build/test job, gated by ACCEPT_QNX_LICENSE. It builds with CMake and manually invokes selected test binaries. | It is not CTest-driven and was absent from the sampled run. Record as gated/not verified, not as an unconditional paused or passing job. |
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
|---|---|---|
| Local smoke | ekr_loop, ekr_loop_upcall | CTest smoke on POSIX and Windows CMake; directly invoked by NMake. Also included in the Switch CTest-derived manifest. |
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


### 3.9 Integration-test investigation deferred until after core test workflows

The integration-test work is intentionally **not part of the initial Task 2 implementation**. It is the final workflow to design and implement, after the build-system, smoke and regression workflows are working and their coverage is verified.

Current evidence and conclusions:

- Historical Buildbot FreeBSD build 63 invoked `st_client`, `http_client` and `http_client_upcall`, in addition to `ekr_loop` and `ekr_loop_upcall`. The recovered evidence establishes these invocations, not a complete successful test history or the full remote server implementation.
- `st_client` uses AF_CONN over a UDP socket. In-tree `ekr_server` is its transport-side counterpart, but their current association shutdown behaviour does not match: the client waits for peer disconnect/error, while the server does not close on receipt of application data. Historical Buildbot logs also show st_client timeouts.
- `http_client` and `http_client_upcall` use ordinary IPv4/IPv6 SCTP stream sockets with UDP encapsulation, send PPID 63 and wait for the server to close the association. In-tree `daytime_server` and `daytime_server_upcall` are closer lifecycle matches: they accept, send one response and close, but are IPv4-only and use a different PPID/service. The clients do not validate response content or PPID. `echo_server` and `echo_server_upcall` support IPv4/IPv6 and UDP encapsulation but do not perform the same one-response-and-close lifecycle.
- No evidence currently proves that an external server source file is missing from the repository. The exact historical HTTP/SCTP responder and its relationship to the in-tree examples remain unconfirmed. Do not assume the examples are drop-in equivalents; reproduce and compare behaviour before adapting them.
- The current fork/RC `remote-lab-tests` job is an opt-in addition, guarded by `SCTP_LAB_ENABLED`; it is not present in the inspected upstream master workflow. Its exact introducing commit, original owner, server implementation and purpose remain untraced.
- The historical IPv4 endpoint `10.0.11.80` is RFC 1918 private space. `2003:a:e03:d411::80` is IPv6 global-unicast space, not ULA. These defaults do not establish the lab's physical/network location or prove that the historical Buildbot and current opt-in workflow use the same host.
- A local reproduction likely needs at least two deliberately specified peer scenarios: AF_CONN-over-UDP with deterministic association shutdown, and IP-SCTP-over-UDP-encapsulation for IPv4 and IPv6 with deterministic response and shutdown. The local server lifecycle, client exit conditions, port configuration, readiness, cleanup and expected output must be verified.
- The historical Buildbot communication coverage is not considered replaced by the current opt-in job, which was skipped in the sampled run. Keep the remote lab unchanged as optional additional interoperability coverage while investigating; do not remove it or claim parity.

**Agreed sequencing:** defer the integration-test workflow and local peer implementation until last. First complete and verify the core Task 2 separation and the ordinary smoke/regression test paths. Then return to the historical Buildbot evidence, determine exact client/server behaviour, prototype local peers from existing examples or minimal dedicated responders, compare scenarios, and only then decide CTest labels and platform expansion. The eventual target is to run applicable integration scenarios across the same broad platform set used for smoke/regression testing, subject to demonstrated OS/network capability. Do not promise universal platform support before testing.



### 3.10 Task 2 implementation baseline: Windows CTest branch

Task 2 is being implemented on `ci/separate-build-test-workflows`, created from `feature/windows-ctest-coverage` at PR #63 head `4b870ce1393331a450b0c74c3554ca5a2ac108e0`. This branch, not the earlier PR #782 snapshot in Section 3.7, is the implementation baseline.

Reconciliation against its live files found material differences from the earlier inventory:

- `programs/CMakeLists.txt` now registers `test_libmgmt` and `test_timer` with the regression label, in addition to the expanded reset, callback, reentrancy and race tests. The exact count must be generated from CTest on the target branch during implementation; do not reuse the earlier 31/30 count.
- The Windows CMake guards have been expanded: portable AF_CONN tests are built on Windows, and the pthread-dependent regression targets are enabled for MinGW via winpthreads while remaining excluded from native MSVC. MinGW now runs a six-configuration feature matrix and the regression label on the full IPv4+IPv6+invariants configuration. This is materially broader than the PR #782 baseline's two-test MinGW smoke coverage.
- NMake x64 and x86 now invoke the `test` target in addition to building the programs. Preserve its exact test inventory.
- The Switch helper derives its test manifest from CTest and the current workflow runs two configurations: IPv4+invariants with all registered tests, and IPv4 standard with smoke tests. The workflow currently expects 35 total Switch invocations. Preserve both invocations and their manifest/runner behaviour.
- Meson currently registers `test_getaddrs` plus `ekr_loop` and `ekr_loop_upcall` in the `smoke` suite (the loop tests are marked non-parallel). The workflow invokes `meson test --suite smoke` on Ubuntu and Debian. This corrects the older register statement that Meson only registered `test_getaddrs` and did not run tests; that statement applies to the older PR #782 snapshot, not this implementation base.
- `.github/scripts/build-unix.sh` still combines Autotools bootstrap/configure/build/distclean with six CMake feature configurations, smoke tests in all six, and regression tests in the full IPv4+IPv6+invariants configuration. Debian Forky runs Autotools and Meson directly, then calls the helper, duplicating Autotools. This is the primary Task 2 separation target.
- The current `.github/workflows/build-with-cmake.yml` also contains Apple SDK, QNX (explicitly disabled with `if: false`), BSD, ARMv7, OpenIndiana, GNU Hurd, Windows, Switch, remote-lab and 36-job Ubuntu/macOS/Windows CMake matrix paths. Cppcheck and scan-build are embedded in the full-feature Ubuntu matrix job. Keep the remote-lab job unchanged and defer its replacement/design to the final integration task.

These branch-specific facts supersede conflicting older workflow/test-count claims in Section 3.7 when implementing Task 2. The historical inventory remains useful for explaining what the earlier RC branch did, but Task 2 must preserve the richer Windows CTest branch behaviour.



### 3.11 Task 2 implementation state on `ci/separate-build-test-workflows`

The first implementation pass separates the build/test responsibilities while retaining the original platform definitions and build inputs.

**New or refactored files**

| File | Current responsibility |
|---|---|
| `.github/workflows/build-with-cmake.yml` | CMake build compatibility only for the native/platform build jobs and 36-job build/install matrix. Apple SDK, QNX (still disabled), BSD, ARMv7, OpenIndiana, GNU Hurd, Windows, and Switch remain here. The existing opt-in remote-lab job is intentionally unchanged for the later integration task. |
| `.github/workflows/build-autotools.yml` | Autotools bootstrap/configure/build across Ubuntu, Debian Forky, macOS, BSDs, Raspberry Pi OS ARMv7, OpenIndiana and GNU Hurd. Debian retains install and pkg-config validation; pkg-config dependencies are retained for Ubuntu, Debian, Raspberry Pi OS and GNU Hurd. No `make check`. |
| `.github/workflows/build-meson.yml` | Meson configure/compile on Ubuntu and Debian Forky only. It does not invoke `meson test`; the same loop smoke and address tests are executed through the canonical CTest path in `test-cmake.yml`. |
| `.github/workflows/test-cmake.yml` | Builds test binaries in the same job that executes them. Uses the six feature configurations for smoke tests and the full IPv4+IPv6+invariants configuration for the regression label on Ubuntu, Debian, macOS, FreeBSD, NetBSD, OpenBSD, DragonFlyBSD, Raspberry Pi OS ARMv7, OpenIndiana and GNU Hurd. Windows retains MSVC x64 smoke across the 12 build-type/feature combinations, MSVC x86 smoke, NMake x86/x64 test targets and MinGW x86/x64 six-configuration smoke plus full-feature regression. The Windows paths are separate MSVC, NMake and MinGW jobs to keep failures and timeouts independently diagnosable. |
| `.github/workflows/abi-check.yml` | Renamed ABI gate; uses libabigail `abidiff` against the fixed 0.9.5.0 baseline, with matching shared-library CMake builds and an uploaded report. Triggered on feature-branch pushes/PRs as well as master. It does not post PR comments. |
| `.github/workflows/cppcheck.yml`, `.github/workflows/scan-build.yml` | Independent Cppcheck and Clang scan-build gates extracted from the Ubuntu CMake matrix. Their analysis configuration and report/failure behaviour are retained. |
| `.github/workflows/cifuzz.yml` | Existing fuzz jobs retained and branch triggers broadened so this feature branch can exercise the same gates. The TSan job's former master-only condition was also removed so all five jobs are eligible on this branch. The ABI workflow follows libtorrent's libabigail `abidiff` approach: fixed baseline tag, matching baseline/candidate shared-library builds, explicit suppression file for identified internal symbols, header-based type analysis, compatibility exit-bit handling and a report artifact. It does not post PR comments. |
| `.github/scripts/build-autotools.sh` | Extracted Autotools-only bootstrap/configure/build helper. Retains timeout handling and optional process diagnostics. |
| `.github/scripts/cmake-feature-matrix.sh` | Shared explicit `build` and `test` modes. Both build all six feature configurations; `test` additionally runs smoke in each and regression once in the full-feature configuration. |
| `.github/scripts/build-unix.sh` | Retained temporarily because the existing remote-lab job still calls it. It is no longer used by the ordinary Autotools, CMake build or CMake test jobs. Remove or replace it only when the deferred integration job is redesigned. |

**CTest inventory reconciled from the implementation branch's `programs/CMakeLists.txt`:**

- POSIX and MinGW: 33 registered tests with IPv4 enabled, 32 with IPv4 disabled. The IPv4-enabled configuration contains 2 smoke and 31 regression tests; without IPv4, 2 smoke and 30 regression tests.
- Native MSVC: the pthread-dependent registrations remain excluded; the workflow explicitly runs the 2 smoke tests. The build matrix remains broad and build-only.
- Switch: its CTest-derived manifest remains in `build-with-cmake.yml`; the current helper/workflow combination expects 33 applications in the full IPv4 configuration plus 2 smoke applications in the second configuration (35 total invocations).
- NMake: the `test` target invokes `ekr_loop.exe` and `ekr_loop_upcall.exe` for both x64 and x86. This remains a toolchain-specific test target rather than CTest because NMake does not generate CTest metadata.
- Meson still declares `test_getaddrs` and the two loop smoke tests, but the new build-only workflow does not invoke them through Meson. Those test behaviours are exercised through CMake/CTest instead.

**Coverage consolidation:** the original 36-job CMake matrix built and ran unfiltered CTest in every configuration. The refactor keeps all 36 CMake build/install configurations in `build-with-cmake.yml`, while moving runtime tests to `test-cmake.yml`. It deliberately avoids repeating the entire regression suite in every feature/build-type combination: smoke runs across the six established feature configurations, and the full regression label runs in the canonical full-feature configuration. Windows smoke remains across its 12 MSVC x64 configurations, with the existing MSVC x86, NMake and MinGW paths preserved. This applies the agreed D-05 coverage policy; it is a reduction in redundant repeated regression invocations, not removal of any registered regression case from the canonical regression run. The resulting CI run evidence is still required before closing Task 2.

**Verification status:** workflow files and helpers have been committed to the implementation branch, but Actions execution evidence is not yet available for these commits.



The first CIFuzz run revealed that the TSan job still retained its previous master-only job condition and was skipped on the feature branch. That condition has been removed; the subsequent run must show the TSan job queued/executed rather than skipped. The Autotools helper workflow was also corrected to retain pkg-config on Raspberry Pi OS and GNU Hurd as in the former combined workflow.



The first ABI execution (run 52125640347) built both libraries successfully but returned an incompatible result because internal implementation functions were exported from both shared libraries and included in the raw ELF symbol comparison. Inspection of the installed `usrsctp.h` found 39 public API functions, all using the `usrsctp_` prefix. The workflow now uses libabigail's `--keep '^usrsctp_.* `sh -n` syntax validation in the local execution environment. This is only shell parsing evidence, not an execution of the CMake/Autotools builds. No GitHub Actions run records have yet been returned for the implementation branch head, so YAML acceptance and runtime workflow behaviour remain unverified. Do not mark Task 2 Done on the basis of source inspection or shell syntax alone.
 Do not mark the workflows or Task 2 verified until the branch has actual workflow runs and their jobs/logs have been checked. In particular, confirm YAML/workflow acceptance, CTest discovered/executed counts, the NMake test targets, Switch manifest count, Debian install/pkg-config checks, static-analysis reports, ABI report, and all CIFuzz jobs.


## 4. Target architecture

The proposed separation is by responsibility, not by operating system alone. Platform-specific jobs remain where necessary, but the test policy and reporting should be consistent.

### 4.1 Proposed workflow ownership

| Workflow | Primary responsibility | Expected contents | Must not become |
|---|---|---|---|
| `.github/workflows/build-with-cmake.yml` | Upstream-style CMake build compatibility | CMake configure/build/install matrix across supported OS/build types/feature combinations. Keep the broad matrix (currently 96 upstream combinations) where practical. | The place where every configuration runs the full regression suite. |
| `.github/workflows/build-autotools.yml` | Autotools compatibility | Bootstrap/configure/build and Debian install/pkg-config validation. Build-only; preserve platform-specific environments. | A second copy of CTest regression execution. |
| `.github/workflows/build-meson.yml` | Meson build compatibility | Meson setup and compile only. Keep the Meson test declarations, but run the common smoke/regression suite through CMake/CTest. | A separate test-selection policy or duplicate regression execution. |
| `.github/workflows/test-cmake.yml` | CMake runtime tests | Build test binaries in the same job; run the existing six-configuration smoke policy and full-feature regression suite through CTest on supported platforms. | A broad build-only compatibility matrix. |
| `.github/workflows/abi-check.yml` | ABI compatibility | Preserve the existing 0.9.5.0 baseline comparison, report and artifact. | A baseline that silently changes. |
| `.github/workflows/cppcheck.yml` and `scan-build.yml` | Independent static analysis | Preserve current Cppcheck and Clang scan-build configuration and report behaviour as separate gates. | Analysis coupled to an unrelated CMake matrix job. |

Names are proposals, not a requirement to split files if the actual workflow boundaries prove clearer another way. The important requirement is explicit ownership and independent failure reporting.

### 4.2 Proposed scripts and reusable actions

- Use `.github/scripts/build-autotools.sh` for Autotools bootstrap/configure/build and `.github/scripts/cmake-feature-matrix.sh` for explicit CMake build/test modes. The legacy `build-unix.sh` remains only for the existing remote-lab job until the deferred integration work.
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
- Do not repeat the full regression suite in every CMake feature/build-type combination; retain smoke coverage across the six feature configurations and run the full regression label in the canonical full-feature configuration.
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

**Current status:** In progress (implementation branch created from PR #63 head; live branch-specific baseline reconciled in Section 3.10; no workflow files changed yet).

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

**Why:** Meson is a portability/cross-compilation build-system option, not the project's expanded regression framework. The current candidate registers `test_getaddrs` only; the workflow compiles Meson targets but does not invoke `meson test`.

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

**Current status:** Blocked / gated (the job requires ACCEPT_QNX_LICENSE, was absent from run 51777187909, and still uses manual test invocations rather than CTest).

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
| D-09 | Treat Meson as a separate build-system compatibility path; do not imply it runs loop smoke tests unless they are registered and invoked. | Live candidate meson.build registers test_getaddrs only, and the workflow does not run meson test. Earlier loop-test serialization notes belong to an earlier working branch. | Current candidate state verified |
| D-10 | Use libtorrent CI as a source of patterns, not a template to copy. | Independent ABI/static/fuzz workflows and reusable actions are useful; its build/test ownership differs. | Agreed |
| D-11 | Keep executable targets, registered tests, workflow invocations and passed test results as separate inventory facts. | Live CMake, Meson, Autotools and NMake files demonstrate that programs can be built without being registered or run; remote tests also depend on opt-in external services. | Agreed |
| D-12 | Use the live PR #782 source and Actions logs as the authoritative Task 1 baseline; correct the earlier 33-test/MinGW/Meson/Switch assumptions. | Candidate head de062d2 and run 51777187909 show 31 CTest registrations with IPv4, 25 regression labels, three unlabelled tests, Windows smoke-only registration, Meson build-only execution and a 31/31 Switch run. | Recorded |
| D-15 | Keep build-system compatibility and runtime CTest ownership separate, while retaining QNX and Switch in the existing CMake workflow. | The implementation branch contains expanded Windows, Switch and Meson test behaviour beyond the earlier PR #782 snapshot. New build-only Autotools/Meson workflows, CMake build workflow and CTest workflow preserve those platform-specific paths; the Switch adapter and disabled QNX job remain in the CMake workflow. | Implemented; execution verification pending |
| D-16 | Build CTest binaries in the same job that executes them; consolidate repeated regression runs to the canonical full-feature configuration while retaining feature-matrix smoke coverage. | Avoid artifact coupling and unnecessary full-suite repetition. The 36-job CMake build/install matrix remains intact; runtime tests are separated into `test-cmake.yml`. | Implemented in workflow design; execution verification pending |
| D-14 | Defer integration-test workflow design/implementation until after core build, smoke and regression workflows are working. | Historical Buildbot client/server behaviour, in-tree example lifecycle matches, and opt-in remote-lab provenance remain insufficiently established. Preserve current optional lab while investigating; implement local parity and broad platform expansion as the final workflow task. | Agreed |
| D-13 | Label all registered POSIX regression cases consistently; investigate local peers for the historical SCTP communication clients before designing cross-platform integration coverage. | Three previously unlabelled tests now carry the `regression` label. Source review identifies `ekr_server` as the AF_CONN transport peer candidate for `st_client` (but not a complete close/shutdown match) and `daytime_server`/`daytime_server_upcall` as closer IPv4 request/response/close peers for the HTTP clients. IPv6 and one-shot AF_CONN responder behaviour, plus historical lab provenance, remain open. | Implemented / investigation in progress |

## 7. Progress and evidence ledger

Update this section as work lands. Prefer commit and workflow-run links over prose claims.

| Date | Item | Evidence | Result / follow-up |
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

## 8. Open questions that require evidence before final decisions

1. **Per-run regression evidence:** The current source now registers 31 CTest cases in the IPv4-enabled POSIX configuration (2 smoke, 28 regression-labelled, 1 address-labelled); 30 when IPv4 is disabled. The three former unlabelled cases have been assigned the regression label, but a new CI run must confirm the 28-case label selection and execution. Continue recording discovered/executed/skipped results per platform and configuration. Do not carry forward the earlier approximate target of 43 without evidence.
2. **Meson test execution:** Should the registered `test_getaddrs` be invoked through `meson test`, or should Meson remain build-only in CI? The two loop programs are not currently registered as Meson tests.
3. **Historical Buildbot detail:** Can more worker logs or factory definitions be recovered for NetBSD, OpenBSD, macOS, Raspberry Pi ARM, Ubuntu and Windows? Until then, only the known builder list and detailed FreeBSD run are confirmed.
4. **Regression platform set:** Which platforms can reliably execute the full CTest suite, and which should run a defined subset?
5. **Windows compatibility helper ownership:** Which declarations belong in the existing `platform_helpers.h`, and which are specific compatibility shims? Decide based on semantic ownership, not line-count consolidation.
6. **Switch IPv6:** Which IPv6 tests are technically possible under the actual devkitPro/libnx networking stack and CI runtime?
7. **QNX feature matrix:** Can both IPv4 and IPv6 be built and tested in the QNX environment, and what exact CTest subset is supported?
8. **ABI baseline:** The current workflow uses 0.9.5.0 as the fixed baseline and passed in run 51777187847. Any future baseline change requires an explicit decision.
9. **Fuzzing gate:** What exact CIFuzz targets, triggers and execution evidence are required for the release candidate?

Do not resolve these questions by assumption. Record the evidence and decision in Sections 6 and 7.

## 9. Change-control rules for this register

- Keep the numbered task IDs stable. Add new tasks at the end; do not renumber existing tasks when one is completed.
- Update a task's status only when its evidence supports the status.
- For every completed task, record the relevant commit(s), workflow run(s), exact test/build results and any accepted exclusions.
- If scope or architecture changes, add a decision-log entry with the reason and update affected task DoD items.
- Keep this document focused on the 0.9.6.0 release-candidate CI mission. Do not turn it into a general project roadmap.
- The register is a design and progress record; it does not itself implement, enable or merge any CI changes.
` filter alongside both installed header directories, so internal SCTP/socket/mbuf helpers do not masquerade as public ABI changes. The report's two added `usrsctp_sysctl_*` symbols remain visible as compatible additions. Verify the filtered result before accepting this design.

The two extracted POSIX shell helpers passed `sh -n` syntax validation in the local execution environment. This is only shell parsing evidence, not an execution of the CMake/Autotools builds. No GitHub Actions run records have yet been returned for the implementation branch head, so YAML acceptance and runtime workflow behaviour remain unverified. Do not mark Task 2 Done on the basis of source inspection or shell syntax alone.
 Do not mark the workflows or Task 2 verified until the branch has actual workflow runs and their jobs/logs have been checked. In particular, confirm YAML/workflow acceptance, CTest discovered/executed counts, the NMake test targets, Switch manifest count, Debian install/pkg-config checks, static-analysis reports, ABI report, and all CIFuzz jobs.


## 4. Target architecture

The proposed separation is by responsibility, not by operating system alone. Platform-specific jobs remain where necessary, but the test policy and reporting should be consistent.

### 4.1 Proposed workflow ownership

| Workflow | Primary responsibility | Expected contents | Must not become |
|---|---|---|---|
| `.github/workflows/build-with-cmake.yml` | Upstream-style CMake build compatibility | CMake configure/build/install matrix across supported OS/build types/feature combinations. Keep the broad matrix (currently 96 upstream combinations) where practical. | The place where every configuration runs the full regression suite. |
| `.github/workflows/build-autotools.yml` | Autotools compatibility | Bootstrap/configure/build and Debian install/pkg-config validation. Build-only; preserve platform-specific environments. | A second copy of CTest regression execution. |
| `.github/workflows/build-meson.yml` | Meson build compatibility | Meson setup and compile only. Keep the Meson test declarations, but run the common smoke/regression suite through CMake/CTest. | A separate test-selection policy or duplicate regression execution. |
| `.github/workflows/test-cmake.yml` | CMake runtime tests | Build test binaries in the same job; run the existing six-configuration smoke policy and full-feature regression suite through CTest on supported platforms. | A broad build-only compatibility matrix. |
| `.github/workflows/abi-check.yml` | ABI compatibility | Preserve the existing 0.9.5.0 baseline comparison, report and artifact. | A baseline that silently changes. |
| `.github/workflows/cppcheck.yml` and `scan-build.yml` | Independent static analysis | Preserve current Cppcheck and Clang scan-build configuration and report behaviour as separate gates. | Analysis coupled to an unrelated CMake matrix job. |

Names are proposals, not a requirement to split files if the actual workflow boundaries prove clearer another way. The important requirement is explicit ownership and independent failure reporting.

### 4.2 Proposed scripts and reusable actions

- Use `.github/scripts/build-autotools.sh` for Autotools bootstrap/configure/build and `.github/scripts/cmake-feature-matrix.sh` for explicit CMake build/test modes. The legacy `build-unix.sh` remains only for the existing remote-lab job until the deferred integration work.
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
- Do not repeat the full regression suite in every CMake feature/build-type combination; retain smoke coverage across the six feature configurations and run the full regression label in the canonical full-feature configuration.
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

**Current status:** In progress (implementation branch created from PR #63 head; live branch-specific baseline reconciled in Section 3.10; no workflow files changed yet).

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

**Why:** Meson is a portability/cross-compilation build-system option, not the project's expanded regression framework. The current candidate registers `test_getaddrs` only; the workflow compiles Meson targets but does not invoke `meson test`.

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

**Current status:** Blocked / gated (the job requires ACCEPT_QNX_LICENSE, was absent from run 51777187909, and still uses manual test invocations rather than CTest).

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
| D-09 | Treat Meson as a separate build-system compatibility path; do not imply it runs loop smoke tests unless they are registered and invoked. | Live candidate meson.build registers test_getaddrs only, and the workflow does not run meson test. Earlier loop-test serialization notes belong to an earlier working branch. | Current candidate state verified |
| D-10 | Use libtorrent CI as a source of patterns, not a template to copy. | Independent ABI/static/fuzz workflows and reusable actions are useful; its build/test ownership differs. | Agreed |
| D-11 | Keep executable targets, registered tests, workflow invocations and passed test results as separate inventory facts. | Live CMake, Meson, Autotools and NMake files demonstrate that programs can be built without being registered or run; remote tests also depend on opt-in external services. | Agreed |
| D-12 | Use the live PR #782 source and Actions logs as the authoritative Task 1 baseline; correct the earlier 33-test/MinGW/Meson/Switch assumptions. | Candidate head de062d2 and run 51777187909 show 31 CTest registrations with IPv4, 25 regression labels, three unlabelled tests, Windows smoke-only registration, Meson build-only execution and a 31/31 Switch run. | Recorded |
| D-15 | Keep build-system compatibility and runtime CTest ownership separate, while retaining QNX and Switch in the existing CMake workflow. | The implementation branch contains expanded Windows, Switch and Meson test behaviour beyond the earlier PR #782 snapshot. New build-only Autotools/Meson workflows, CMake build workflow and CTest workflow preserve those platform-specific paths; the Switch adapter and disabled QNX job remain in the CMake workflow. | Implemented; execution verification pending |
| D-16 | Build CTest binaries in the same job that executes them; consolidate repeated regression runs to the canonical full-feature configuration while retaining feature-matrix smoke coverage. | Avoid artifact coupling and unnecessary full-suite repetition. The 36-job CMake build/install matrix remains intact; runtime tests are separated into `test-cmake.yml`. | Implemented in workflow design; execution verification pending |
| D-14 | Defer integration-test workflow design/implementation until after core build, smoke and regression workflows are working. | Historical Buildbot client/server behaviour, in-tree example lifecycle matches, and opt-in remote-lab provenance remain insufficiently established. Preserve current optional lab while investigating; implement local parity and broad platform expansion as the final workflow task. | Agreed |
| D-13 | Label all registered POSIX regression cases consistently; investigate local peers for the historical SCTP communication clients before designing cross-platform integration coverage. | Three previously unlabelled tests now carry the `regression` label. Source review identifies `ekr_server` as the AF_CONN transport peer candidate for `st_client` (but not a complete close/shutdown match) and `daytime_server`/`daytime_server_upcall` as closer IPv4 request/response/close peers for the HTTP clients. IPv6 and one-shot AF_CONN responder behaviour, plus historical lab provenance, remain open. | Implemented / investigation in progress |

## 7. Progress and evidence ledger

Update this section as work lands. Prefer commit and workflow-run links over prose claims.

| Date | Item | Evidence | Result / follow-up |
|---|---|---|---|
| 2026-12-26 | CI architecture and current-state inventory discussion | This register; upstream baseline `c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7` | Initial design consolidated; validate against current RC branch before implementation. |
| 2026-12-26 | QNX job paused and Meson loop tests serialised on RC work branch | Commit [ad9fe3f](https://github.com/jasminsehic/usrsctp/commit/ad9fe3f9b109e38e04fe98729a6a88efe013525f); [Actions run 51945468990](https://github.com/jasminsehic/usrsctp/actions/runs/51945468990) | Run was pending at last check; confirm final status. Changes are not part of this register branch unless separately merged/cherry-picked. |
| 2026-12-26 | Register branch created from fork master | `ci-register` | This document is the first register entry. |
| 2026-12-26 | PR #63 consolidated to one commit | [`54fd29d`](https://github.com/jasminsehic/usrsctp/commit/54fd29d13a39db1f2dc850c191be898d74b3ae75) | Replaced the 41-commit PR head with one commit containing the identical final tree and the original PR base as its parent. PR remains open; new CI development can proceed as additional commits. |
| 2026-12-26 | Added source-derived program/test inventory | [PR #63 branch](https://github.com/jasminsehic/usrsctp/tree/feature/windows-ctest-coverage); Section 3.7 | Initial inventory recorded; later live reconciliation corrected the test count and platform execution claims. |
| 2026-12-27 | Deferred integration-test implementation to the final workflow stage | Section 3.9 and Decision D-14 | Current source findings, server-example mismatches, address classification, unknown remote-lab provenance and the agreed sequencing are recorded. Task 2 can proceed without implementing or redesigning `test-integration.yml`; revisit only after the core test workflows are verified. |
| 2026-12-27 | Refined Task 2 workflows and performed static checks | [Windows workflow split 0c1f550](https://github.com/jasminsehic/usrsctp/commit/0c1f550f568e421b88073564a512392c49e219ca); [Autotools pkg-config dependencies 21ae139](https://github.com/jasminsehic/usrsctp/commit/21ae139f04d084d1e74b96064990a05146eb9588); shell helpers passed `sh -n` | Windows MSVC, NMake and MinGW tests are separate jobs; Autotools pkg-config dependencies retained. No Actions runs have been returned for branch commits; workflow verification remains open. |
| 2026-12-27 | Aligned ABI workflow with libtorrent's abidiff approach | [ABI workflow commit 31b2c9f](https://github.com/jasminsehic/usrsctp/commit/31b2c9f19f8da83defa2568a79469693ada69e0c); libtorrent reference `.github/workflows/abi-check.yml` on `arvidn/libtorrent:RC_2_1` | Replaced abi-dumper/abi-compliance-checker with libabigail `abidiff`, matching baseline/candidate shared CMake builds, compatibility exit-bit handling and report artifact. No public PR comment is generated. Verification pending. |
| 2026-12-27 | Corrected feature-branch CIFuzz gating and Autotools package dependencies | [CIFuzz TSan condition 30b8263](https://github.com/jasminsehic/usrsctp/commit/30b826318d9456f9f13cf7020a0551dc6a745ed7); [Autotools pkg-config 08f22fa](https://github.com/jasminsehic/usrsctp/commit/08f22fa5c4bb3265815166d95ea17e49d6a15230) | TSan is now eligible on feature-branch pushes; pkg-config dependencies retained on ARMv7 and GNU Hurd. Earlier run attempts were cancelled by subsequent commits; the final verification run must use the register-updated branch head. |
| 2026-12-27 | Started Task 2 on `ci/separate-build-test-workflows` from PR #63 head `4b870ce1393331a450b0c74c3554ca5a2ac108e0` | Sections 3.10-3.11; branch commits [b5aec07](https://github.com/jasminsehic/usrsctp/commit/b5aec0701bf501022eaa2dd1bfe3c784cafbdd3f), [c389d8c](https://github.com/jasminsehic/usrsctp/commit/c389d8ce3455c347ccc0ca68652ba5afe108f580), [a3c7faa](https://github.com/jasminsehic/usrsctp/commit/a3c7faa5003f71858ae0b331afddd314111dbbf4), [f85fd97](https://github.com/jasminsehic/usrsctp/commit/f85fd9792672e00ace5b312eec833709294756a8), [31a25e1](https://github.com/jasminsehic/usrsctp/commit/31a25e12b1d59d227eb2c392d38e9e1cd5cfbd25), [04a4c66](https://github.com/jasminsehic/usrsctp/commit/04a4c66907eecaed138cc36bc4ddc643f2a10e79), [166d8ec](https://github.com/jasminsehic/usrsctp/commit/166d8ec4fb8e4cc3b7633fce78eae237bc8215d5), [05bfebf](https://github.com/jasminsehic/usrsctp/commit/05bfebf175713611943ffd3cec2efd4f0ddef607), [02be501](https://github.com/jasminsehic/usrsctp/commit/02be5010c45e2b7595df279daa79c3e1d24fbc45), [5cec140](https://github.com/jasminsehic/usrsctp/commit/5cec140ad0e2c02450eff718678dd1f18020c52e), [44a284c](https://github.com/jasminsehic/usrsctp/commit/44a284c4dae4325963aad6d1645aef838bc307cd), [4dfde3f](https://github.com/jasminsehic/usrsctp/commit/4dfde3f7e4d833a4b89f19a265bedea32b0b2724), [c5eb502](https://github.com/jasminsehic/usrsctp/commit/c5eb5026c58a85fbe1b2ac11d1f3fc45e1bf1c9e), [bccf896](https://github.com/jasminsehic/usrsctp/commit/bccf896709cd40e315af7b52a0369907fd59b49c), [1c97925](https://github.com/jasminsehic/usrsctp/commit/1c97925ab6dc58fca639cdae38d441cbd5611f20), [7ac57be](https://github.com/jasminsehic/usrsctp/commit/7ac57bee4b1c5103d986d200e7d77506e9112b86) | Initial separation implemented. Register reconciles 33/32 CTest counts and records the intentional reduction in redundant full-regression repetitions. Actual Actions verification remains outstanding; Task 2 stays In progress. |
| 2026-12-27 | Added the three missing CTest regression labels and documented integration-client/server investigation | [CMake label commit e0cc238](https://github.com/jasminsehic/usrsctp/commit/e0cc2385283cfdc43c09839ddbdf85500235b862); Sections 3.7-3.8 and D-13 | `test_reset_unordered` and both `close_unaccepted_child` variants are now regression-labelled. The register records current source-level client/server mapping, address classification, workflow provenance and unresolved server/lab questions. CI validation remains pending. |
| 2026-12-27 | Completed Task 1 live inventory and evidence reconciliation | [PR #782](https://github.com/sctplab/usrsctp/pull/782), head de062d2; [Cross-platform CI run 51777187909](https://github.com/sctplab/usrsctp/actions/runs/51777187909); [ABI run 51777187847](https://github.com/sctplab/usrsctp/actions/runs/51777187847); [CIFuzz run 51777187865](https://github.com/sctplab/usrsctp/actions/runs/51777187865) | Corrected CTest count/labels, Windows and Meson execution claims, Switch result, QNX/remote-lab gates, static analysis/ABI/fuzz evidence and historical Buildbot mapping. Task 1 marked Done; Task 2 remains Not started. |

## 8. Open questions that require evidence before final decisions

1. **Per-run regression evidence:** The current source now registers 31 CTest cases in the IPv4-enabled POSIX configuration (2 smoke, 28 regression-labelled, 1 address-labelled); 30 when IPv4 is disabled. The three former unlabelled cases have been assigned the regression label, but a new CI run must confirm the 28-case label selection and execution. Continue recording discovered/executed/skipped results per platform and configuration. Do not carry forward the earlier approximate target of 43 without evidence.
2. **Meson test execution:** Should the registered `test_getaddrs` be invoked through `meson test`, or should Meson remain build-only in CI? The two loop programs are not currently registered as Meson tests.
3. **Historical Buildbot detail:** Can more worker logs or factory definitions be recovered for NetBSD, OpenBSD, macOS, Raspberry Pi ARM, Ubuntu and Windows? Until then, only the known builder list and detailed FreeBSD run are confirmed.
4. **Regression platform set:** Which platforms can reliably execute the full CTest suite, and which should run a defined subset?
5. **Windows compatibility helper ownership:** Which declarations belong in the existing `platform_helpers.h`, and which are specific compatibility shims? Decide based on semantic ownership, not line-count consolidation.
6. **Switch IPv6:** Which IPv6 tests are technically possible under the actual devkitPro/libnx networking stack and CI runtime?
7. **QNX feature matrix:** Can both IPv4 and IPv6 be built and tested in the QNX environment, and what exact CTest subset is supported?
8. **ABI baseline:** The current workflow uses 0.9.5.0 as the fixed baseline and passed in run 51777187847. Any future baseline change requires an explicit decision.
9. **Fuzzing gate:** What exact CIFuzz targets, triggers and execution evidence are required for the release candidate?

Do not resolve these questions by assumption. Record the evidence and decision in Sections 6 and 7.

## 9. Change-control rules for this register

- Keep the numbered task IDs stable. Add new tasks at the end; do not renumber existing tasks when one is completed.
- Update a task's status only when its evidence supports the status.
- For every completed task, record the relevant commit(s), workflow run(s), exact test/build results and any accepted exclusions.
- If scope or architecture changes, add a decision-log entry with the reason and update affected task DoD items.
- Keep this document focused on the 0.9.6.0 release-candidate CI mission. Do not turn it into a general project roadmap.
- The register is a design and progress record; it does not itself implement, enable or merge any CI changes.
