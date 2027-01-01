# Linux I-DATA FSN: vanilla-kernel validation plan

> **PR #72 source of truth.** This document owns the side-quest goal, design decisions, task checklist and progress log. Update it in every PR #72 implementation commit. Keep PR #71 focused on kernel interoperability; do not use its `KERNEL-SCTP-INTEROPERABILITY-PLAN.md` as the side-quest tracker.

## Goal and acceptance criterion

Establish whether the previously observed Linux SCTP I-DATA receive/reassembly failure is reproducible on an unmodified upstream Linux kernel, independent of a distribution kernel and independent of PR #71's interoperability harness.

The acceptance test is a disposable x86-64 QEMU guest booted with a kernel built from an official, unmodified kernel.org mainline source release. The native Linux SCTP server and the usrsctp client both run inside that guest. The guest's `/proc/sys/kernel/tainted` value must be zero before the test starts and remain zero during the reproduction. A failure on the Actions host kernel or on an Ubuntu distribution kernel is preliminary evidence, not acceptance.

As of 2026-12-23, kernel.org listed mainline 7.4, stable 7.3.11 and longterm 6.18.71. Pin the exact source version and archive checksum/signature in each run; use the latest mainline release available when validation executes. For a suspected regression, also test the relevant supported stable/longterm series after mainline.

## Why QEMU on GitHub Actions

Build the kernel on a standard `ubuntu-24.04` GitHub-hosted runner, then boot that kernel as a guest with `qemu-system-x86_64`. Do not attempt to replace or reboot the Actions runner's host kernel.

- **Build host:** Ubuntu Actions runner; supplies the compiler, kernel build dependencies and QEMU executable.
- **Guest:** clean, minimal userspace containing the standalone reproducer, `tcpdump`, SCTP userspace libraries and diagnostic tools.
- **Kernel:** built from the unmodified official kernel.org mainline tarball, with SCTP built in (`CONFIG_IP_SCTP=y`) and only the virtual devices/filesystems required by QEMU.
- **Topology:** loopback inside the guest. The native Linux SCTP server and usrsctp client communicate inside the guest using the existing UDP-encapsulated SCTP setup. No external network access is required during the test.
- **Evidence export:** expose a host output directory to the guest using QEMU virtio-9p (`-virtfs local,...`) or a dedicated results disk. The guest writes logs and pcaps there; the runner uploads the directory as an Actions artifact.

GitHub-hosted runners may not expose `/dev/kvm`. Therefore, the reproducible default should be QEMU TCG (`-accel tcg,thread=multi`), which does not require nested virtualization. Use KVM only as optional acceleration when the runner explicitly exposes it; the result must not depend on KVM availability. A small guest and two-vCPU TCG configuration should be sufficient for this focused test, though slower than KVM.

## Dedicated Actions workflow

The dedicated workflow `.github/workflows/linux-idata-vanilla-kernel.yml` is implemented on this branch. It builds the signed kernel.org release, prepares the guest userspace, boots the unmodified kernel under QEMU TCG, runs both cases, and uploads `.idata-ci/` evidence. The numbered sequence below describes the workflow's validation stages and required behavior:

1. Run on `ubuntu-24.04`; install `build-essential`, `bc`, `bison`, `flex`, `libssl-dev`, `libelf-dev`, `dwarves`, `qemu-system-x86`, a minimal rootfs builder, `busybox-static`, `tcpdump`, `libsctp-dev`, `libusrsctp-dev`, `pkg-config` and artifact utilities.
2. Download the pinned mainline source tarball and detached signature from kernel.org. Verify the signature with the kernel.org release signing key before extracting. Record the source URL, version, signature verification result and archive SHA-256.
3. Configure a minimal x86-64 kernel from the source tree. Build SCTP into the kernel rather than loading an out-of-tree or DKMS module. Enable QEMU boot/storage/console features and, if using a 9p shared directory, `CONFIG_NET_9P`, `CONFIG_NET_9P_VIRTIO` and `CONFIG_9P_FS`. Preserve the resulting `.config`.
4. Build the standalone client/server and create a minimal guest root filesystem. Include only the userspace dependencies needed by the reproducer and diagnostics. Do not install third-party kernel modules or DKMS packages in the guest.
5. Boot the freshly built `bzImage` with QEMU TCG. Use a serial console and bounded boot/test timeouts. Mount the host evidence directory through virtio-9p (or use a results disk).
6. Before testing, save `uname -a`, `cat /proc/version`, guest userspace/rootfs identity, `cat /proc/sys/kernel/tainted`, relevant `sysctl net.sctp.*`, `/proc/net/sctp/eps`, `/proc/net/sctp/assocs`, and initial `dmesg`. Abort acceptance if initial taint is nonzero.
7. Run the single-message fragmentation control and two-stream interleaving case. Capture both directions on loopback with full snap length. Save client/server logs, pcap, decoder CSV, exit statuses and post-test diagnostics. Save `dmesg`, taint, SCTP sysctls and `/proc/net/sctp` state again after testing.
8. Shut down the guest cleanly, verify all required outputs exist, and upload them with the kernel `.config`, source/version/signature metadata and QEMU command line.

The runner's own `uname -r` and taint state are build-host metadata only. They are not the kernel under test.

## Kernel configuration and guest details

Start with upstream x86-64 `defconfig`, then enable the minimum guest requirements. At minimum, ensure the final config has:

- `CONFIG_NET=y`, `CONFIG_INET=y`, `CONFIG_IP_SCTP=y`
- `CONFIG_PROC_FS=y`, `CONFIG_SYSFS=y`, `CONFIG_TMPFS=y`, `CONFIG_DEVTMPFS=y`
- `CONFIG_BLK_DEV_INITRD=y` if using an initramfs
- serial console support for deterministic QEMU logs
- virtio block/PCI support if using a virtual disk
- 9p filesystem and virtio transport support if exporting the evidence directory with `-virtfs`

Attach the actual config from every run; do not rely only on requested options. Keep optional debug features consistent across kernel versions and record enabled sanitizers/debug options. The acceptance kernel must contain no local source patches.

## Evidence required for a report

Each QEMU run must preserve:

- Mainline source version, official source URL, signature verification output and SHA-256
- kernel `.config`, `uname -a`, `/proc/version`, architecture and guest userspace/rootfs identity
- guest taint value before and after testing (both zero for a clean reproduction)
- complete `dmesg` before and after, including warnings, errors and SCTP messages
- all relevant `net.sctp.*` sysctls before and after
- `/proc/net/sctp/eps` and `/proc/net/sctp/assocs` before, during failure where obtainable, and after
- client/server logs, test case, payload/fragment sizes, stream IDs, EOR behavior and exit statuses
- full-length bidirectional pcap and decoded CSV containing timestamps, direction, UDP tuple, TSN, stream ID, B/M/E/U flags, MID and PPID/FSN
- QEMU command line, host runner metadata and whether TCG or KVM was used

A timeout or missing echo alone does not prove an FSN defect. Establish that the control behaves as expected, that two-stream traffic actually interleaves at the receiver, and that the pcap contains the complete sequence needed to identify the first non-B fragment's FSN. Independently inspect the pcap with Wireshark/tshark. Reconcile the sequence with RFC 8260 Section 2.1 and applicable errata before describing standards nonconformance.

## Upstream reporting preparation

1. Search Lore and relevant linux-sctp/netdev archives for matching reports and fixes. Join an existing discussion rather than opening a duplicate.
2. Re-read current upstream `MAINTAINERS` and use `scripts/get_maintainer.pl` against relevant SCTP source paths to identify current recipients. Do not assume historic recipient lists are current.
3. If this is a regression, identify last known good and first known bad supported versions and consider `git bisect`.
4. Prepare a plain-text email with concise subject, summary, exact reproduction steps, tested vanilla version, guest userspace details and links to evidence. Include `.config`, `dmesg`, taint, sysctls, `/proc/net/sctp`, pcap and decoded sequence.
5. Do not send a report until vanilla reproduction and packet-level FSN interpretation are independently verified. No email or public issue is sent as part of this work.

## Initial status assessment: 2027-01-01 (superseded by current-head update below)

This assessment supersedes the earlier PR/branch snapshot in the progress log below. It is based on the current PR #72 head and the files present at that commit.

### Repository state

- PR #72 is open and GitHub reports it mergeable.
- Head branch: `investigation/linux-idata-vanilla-kernel`.
- Exact head commit inspected: `e88d1e89574f7f8e3b662ba1854b6e0705e1bbca`.
- Base branch: `release/0.9.6.0-candidate-upstream`, base SHA `4997cb6ae9134c0204cb6d59e6c96c05a7b3bbf2`.
- PR contains 3 commits and 9 changed files (961 additions, no deletions). The PR description is empty.
- The nine files are the three investigation/validation documents and the Makefile, README, client, native Linux server, launcher and decoder under `tools/linux-idata-fsn-repro/`.
- The branch is based on the release-candidate base, not PR #71. No PR #71 files or workflow changes are part of this side-quest scope.

### Verification matrix

| Item | Current evidence | Status |
|---|---|---|
| Earlier Linux interoperability failure | PR #71 experiment run 53103234198 on Ubuntu 24.04.5 / `7.0.0-1020-azure`; association negotiated I-DATA, but echo was not delivered | Reproduced on a distribution/Azure kernel only |
| FreeBSD comparison | Same earlier workflow reported successful payload/interleaving test on FreeBSD 15 | Preliminary control only |
| Standalone reproducer source | Nine PR files inspected; README describes 64 KiB messages, 4 KiB partial sends, one-stream fragmentation control and two-stream interleaving | Source present; not yet independently built or run |
| Standalone client/server compilation | No build output or test artifact is present in the branch or supplied evidence | Not verified |
| Decoder correctness on real traffic | Decoder source inspected; no generated pcap/CSV is present | Not verified |
| Official kernel.org source/signature | No source archive, signature result or SHA-256 evidence | Not started |
| Vanilla mainline kernel build | No kernel source tree, .config or build evidence | Not started |
| QEMU TCG guest | No guest image, boot log or QEMU evidence | Not started |
| Guest taint gate | No guest pre-test or post-test taint record | Not verified |
| Required diagnostics | No vanilla guest dmesg, sysctls, SCTP proc snapshots or endpoint logs | Not verified |
| Packet-level FSN analysis | No standalone pcap or independently checked TSN/MID/stream/B/M/E/FSN sequence | Not verified |
| RFC 8260 / errata conclusion | Draft records a hypothesis only; no wire-based standards analysis | Not verified |
| Upstream duplicate search / recipients | No current Lore search or MAINTAINERS/get_maintainer.pl result recorded | Not started |
| Public report | Draft only; no email or issue sent | Correctly unsent |

### Current PR checks

For head `e88d1e89574f7f8e3b662ba1854b6e0705e1bbca`, the current pull-request workflow snapshot includes:

- Meson build: completed successfully.
- Clang scan-build: completed successfully.
- CIFuzz: in progress; several jobs had completed successfully while the full corpus audit remained in progress.
- SCTP integration tests, CMake build, Autotools build and CMake tests: queued at the time of inspection.

These are ordinary repository checks. They do not compile or execute `tools/linux-idata-fsn-repro/`, do not build a vanilla kernel and do not provide acceptance evidence for this investigation. Queued and in-progress checks are not failures. Recheck them before making a final CI assessment.

### Immediate next work

The highest-priority incomplete task remains an independent build/validation of the standalone client and server. Only after that build is known-good should the kernel.org signature-verified source download, kernel build and QEMU guest implementation proceed. Do not add a workflow YAML without explicit approval. A local attempt to clone the branch in the current execution environment was blocked because DNS resolution for github.com is unavailable; this is an execution-environment limitation, not a project test result. No compilation result is claimed.

## Preliminary RFC/source cross-check: 2027-01-01

A read-only source and standards cross-check was performed while the independent build is blocked. This is stronger than the earlier unverified source-note, but it is not packet-level or vanilla-kernel reproduction evidence.

- RFC 8260 Section 2.1 states that the B-fragment carries PPID and its FSN is implicitly 0. A non-B fragment carries the FSN, and FSN enumerates all fragments from 0, incrementing by 1. Consequently, the first non-B fragment follows the implicit B-fragment FSN 0 and must carry FSN 1.
- The current upstream Linux `net/sctp/stream_interleave.c` source initializes `cfsn = 0` in `sctp_chunk_assign_mid()` and assigns `htonl(cfsn++)` to non-B fragments. This assigns FSN 0 to the first non-B fragment. The receive reassembly routines initialize `next_fsn = 0` and accept that value as the first continuation.
- The usrsctp `usrsctplib/netinet/sctp_output.c` send path initializes per-message `sp->fsn = 0`, uses PPID when `sp->fsn == 0` for the B fragment, then increments the counter. Its first non-B fragment therefore carries FSN 1.
- This establishes a source-level numbering discrepancy between current Linux and usrsctp and a prima facie mismatch with the RFC 8260 field definition. It does not establish which bytes were sent in the earlier failed experiment, nor that this discrepancy alone caused the observed receive failure.
- The official RFC 8260 errata record has not yet been conclusively checked. Treat the standards conclusion as preliminary until the errata search is completed and the pinned kernel release is inspected.
- References: RFC 8260 Section 2.1 (https://www.rfc-editor.org/rfc/rfc8260.html); Linux source `net/sctp/stream_interleave.c`; usrsctp source `usrsctplib/netinet/sctp_output.c`.

The next verification remains compiling the standalone reproducer, followed by a pcap that demonstrates the actual first non-B FSN and the full TSN/SID/MID/B/M/E sequence. Do not alter either implementation or infer packet contents from source.

## CI scope reduction: 2027-01-01

The user authorized disabling Actions unrelated to the vanilla-kernel reproducer on this dedicated branch. The eight general-purpose workflows below now exclude `investigation/linux-idata-vanilla-kernel` from automatic `pull_request` runs:

- `.github/workflows/build-autotools.yml`
- `.github/workflows/build-meson.yml`
- `.github/workflows/build-with-cmake.yml`
- `.github/workflows/cifuzz.yml`
- `.github/workflows/cppcheck.yml`
- `.github/workflows/scan-build.yml`
- `.github/workflows/test-cmake.yml`
- `.github/workflows/test-integration.yml`

The ABI workflow already restricts pull requests to `master`, so it does not run for this branch and needed no change. Existing push filters are limited to `master` and `release/**`; they likewise do not include this branch. Manual `workflow_dispatch` remains available and was not removed for other branches. No new workflow was added.

This is a branch-specific exclusion, not a repository-wide disabling of CI. It preserves normal CI on all other branches and PRs. It also means no GitHub Actions workflow currently performs the vanilla-kernel reproduction; that implementation remains a separate open task requiring a dedicated runner workflow or manual build host. The user has not authorized adding a new workflow file.

Runs already queued or running before these trigger changes may still complete; the available GitHub integration exposes run/job reads but no cancellation action. Do not interpret those older runs as current required checks for the side-quest.

### Current branch state after CI scope reduction

- Eight workflow trigger files changed as listed above.
- No PR #71 files or branch changed.
- No workflow YAML was added; only existing workflow triggers were narrowed for this branch.
- No kernel build, QEMU boot, or reproducer execution has yet occurred.
- The top priority remains obtaining a network-enabled build host to compile and execute the standalone programs, then building the official signed kernel.org source and guest.

## RFC 8260 errata check: 2027-01-01

Checked the RFC Editor's current errata search for RFC 8260 using the Errata link on the RFC Editor information page. The query returned **"No matching errata found."** This removes the previously recorded errata-check blocker, subject to the usual possibility of later submissions.

The normative text and example are internally consistent on the FSN sequence:

- Section 2.1 says the B fragment's FSN is implicitly 0.
- The FSN enumerates all fragments of one user message starting at 0 and increasing by 1.
- Figure 2 labels each fragment as SID/MID/FSN and depicts a message's fragments with FSNs 0, 1, and 2. Thus, the first non-B fragment is FSN 1.
- Section 2.2.2 confirms the first fragment has B set and subsequent fragments are identified by FSN.

This confirms the textual reading used in the source-level discrepancy analysis. Linux's current sender code assigning 0 to the first non-B fragment is inconsistent with this sequence, while the inspected usrsctp and FreeBSD sender paths assign 1. The claim remains source-level pending an actual capture from the standalone reproducer and a vanilla-kernel run. RFC Editor errata process/status documentation: https://www.rfc-editor.org/series/rfc-errata/.

## Correction and effective CI suppression: 2027-01-01

The first CI-suppression attempt used `pull_request.branches-ignore`. GitHub evaluates that filter against the PR **base** branch, not the source/head branch, so it did not suppress runs for PR #72. That ineffective filter has been removed.

The effective branch-specific guard is now applied to every job in the eight general-purpose workflows:

```yaml
if: github.head_ref != 'investigation/linux-idata-vanilla-kernel' && github.ref != 'refs/heads/investigation/linux-idata-vanilla-kernel'
```

This skips jobs when the investigation branch is the PR source branch, or when a workflow is manually dispatched against that branch. It does not affect normal PRs or manual dispatches on other branches. Existing push triggers remain limited to master/release branches. The ABI workflow already targets PRs against master only and is not applicable to PR #72's release-candidate base.

The earlier incorrect statement that `branches-ignore` had disabled these runs is superseded. Runs triggered before the job guards were pushed may continue; the available connected GitHub tools do not expose a cancel-run operation. Subsequent PR runs should show jobs skipped, not queued for execution. No dedicated reproducer workflow has been added.

## Latest execution state: 2027-01-01

- Current branch head at this update: `b0c864b98ec388cb765cd02ab79dcb60a966da07`.
- PR #72 remains open. GitHub's mergeability field was temporarily `false` while GitHub recalculated after the sequence of small commits; no conflict details have yet been retrieved. Recheck before concluding there is a merge conflict.
- The corrected job-level guards are effective: recent runs for the investigation branch show ordinary jobs with conclusion `skipped` (including Cppcheck, Meson, CMake build, Clang scan-build and CMake test matrix jobs). Some older runs were cancelled as newer commits superseded them. This is expected and is not a test failure.
- The branch's general CI has therefore been suppressed. There is still no dedicated vanilla-kernel reproduction workflow; none was added because approval to add a workflow file has not been given.
- Updated `run-linux.sh` to support SCTP built into the kernel. It now checks for the SCTP sysctl interface first, invokes `modprobe sctp` only when that interface is absent, and verifies both required SCTP sysctls before changing them. This avoids assuming a loadable SCTP module in the planned `CONFIG_IP_SCTP=y` QEMU guest.
- This launcher change has not yet been compiled or executed. Shell syntax and runtime behavior still require validation on a Linux host.
- The RFC errata lookup for RFC 8260 returned no matching errata. The FSN numbering interpretation is supported by RFC 8260 Section 2.1 and Figure 2, but the actual wire sequence is still unobserved.

## Kernel source pin candidate and build-host network check: 2027-01-01

The kernel.org release index currently identifies mainline **7.4** (released 2026-12-20), stable **7.3.11** and longterm **6.18.71** (both updated 2026-12-23). The mainline archive and detached signature are expected at:

- `https://www.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.xz`
- `https://www.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.sign`

Do not record a checksum until the archive is actually downloaded and hashed. Kernel.org documents that release tarballs have OpenPGP signatures and that the detached signature must be verified against the corresponding uncompressed `.tar` archive; its published signer fingerprints and verification guidance must be captured in the evidence bundle.

A direct network check from the current container failed DNS resolution for both `github.com` and `www.kernel.org`. Therefore the current environment cannot fetch either the repository source archive or the kernel release. This confirms the previously observed build-host blocker. No source archive was downloaded and no checksum/signature verification or compilation was attempted.

## Task tracking

- [x] Extract the standalone reproducer from PR #71 into an independent side-quest branch/PR.
- [x] Separate single-message fragmentation control from two-stream interleaving in the source package.
- [x] Define vanilla-kernel/QEMU acceptance architecture and required evidence.
- [ ] Build and validate standalone client/server on the build host (highest priority; source inspected, compilation still unverified; current environment cannot resolve github.com).
- [ ] Implement kernel.org source download and signature verification.
- [ ] Implement minimal vanilla kernel configuration and build.
- [ ] Implement clean QEMU guest rootfs and evidence-directory export.
- [ ] Boot vanilla kernel under QEMU TCG and verify guest taint is zero before testing.
- [ ] Run both reproducer cases in the QEMU guest and preserve all required evidence.
- [ ] Verify packet-level FSN sequence and RFC 8260 interpretation (normative reading and errata search now checked; pcap/vanilla-kernel verification outstanding).
- [ ] Repeat on another supported mainline/stable kernel version if needed.
- [ ] Search current Lore archives and determine recipients from current MAINTAINERS.
- [ ] Update report draft with exact verified results; keep it unsent pending explicit user authorization.

## References

- Linux kernel issue reporting: https://docs.kernel.org/admin-guide/reporting-issues.html
- Linux kernel releases: https://www.kernel.org/
- Linux kernel quick build guide: https://docs.kernel.org/admin-guide/quickly-build-trimmed-linux.html
- SCTP mailing list: https://lore.kernel.org/linux-sctp/
- Networking mailing list: https://lore.kernel.org/netdev/


## Progress log

### 2027-01-01: PR #72 isolation and tracking

- PR: https://github.com/jasminsehic/usrsctp/pull/72
- Branch: `investigation/linux-idata-vanilla-kernel`
- PR #72 is based directly on `release/0.9.6.0-candidate-upstream`, not on PR #71. The standalone reproducer and this validation plan therefore remain independent of the primary interoperability work.
- Confirmed that the two earlier side-quest documents, `docs/linux-idata-fsn-investigation.md` and `docs/linux-idata-fsn-defect-report-draft.md`, had also been included in PR #71. Removed both from the PR #71 branch in commit `eaa696335336b1a19b17d3794a46e11af1b873af`; their maintained versions are in PR #72.
- PR #71's latest head after the removal is `eaa696335336b1a19b17d3794a46e11af1b873af`. PR #72 head at the start of this log entry is `5f6092b1e5da6ecf2491a94fabe4ded91c8185ab`.
- PR #72's initial check suite contains approximately 30 jobs. This is expected from its clean base: the base branch's existing pull-request workflows do not have PR #71's branch-specific exclusions for `release/0.9.6.0-candidate-upstream`. PR #71 changed seven workflow files to add those exclusions, so its PR check set is much smaller. PR #72 deliberately does not inherit those workflow edits, preserving independence. No workflow YAML is changed by this side quest.
- The first PR #72 checks are still queued/running; do not interpret queued checks as failures. The full vanilla-kernel/QEMU implementation and all runtime evidence tasks remain open.
- No public Linux issue or mailing-list email has been sent.

### Next implementation steps

1. Build the standalone client/server and verify the package compiles without relying on PR #71 targets.
2. Implement a pinned kernel.org source fetch and signature verification.
3. Build an unmodified mainline x86-64 kernel with the minimum QEMU/SCTP config.
4. Construct a minimal guest userspace and boot the kernel under QEMU TCG.
5. Collect the full pre-test and post-test evidence described above; require taint value zero.
6. Run the fragmentation control and two-stream interleaving case; decode and independently inspect the pcap.
7. Update this log with exact commit IDs, CI run IDs, kernel version and artifact locations after each meaningful milestone.


### 2027-01-01: current-head audit

- Inspected PR #72 head `e88d1e89574f7f8e3b662ba1854b6e0705e1bbca`, all nine changed paths, the standalone README/Makefile/launcher/client/server/decoder, and the current Actions run snapshot. The detailed verification matrix above records what is and is not established.
- Current PR checks are not reproducer checks. Meson and scan-build completed successfully; CIFuzz was still running and the integration/CMake/Autotools/test workflows were queued when inspected. Do not treat these as evidence that the side-quest sources compile or run.
- The standalone source package still has no build log, pcap, decoder output, kernel.org signature verification, QEMU guest or vanilla-kernel evidence. The previous Ubuntu Azure-kernel observation remains preliminary.
- Attempted to clone the branch for a local build, but the current execution environment could not resolve github.com. No source files were changed and no build result is claimed. Continue with independent source review and retry the build in a network-enabled build environment.
- No workflow YAML was added; PR #71 was not modified; no public communications were sent.


### 2027-01-01: preliminary RFC/source cross-check

- Checked RFC 8260 Section 2.1 against current Linux and usrsctp sender source. RFC semantics make the first non-B FSN 1 because the B fragment's FSN is implicitly 0. Current Linux source assigns 0 to its first non-B fragment; the usrsctp sender assigns 1. This is a concrete source-level discrepancy, not yet a verified packet-level defect.
- The RFC errata search remains open. No vanilla kernel has been built or booted, and no standalone pcap exists. Keep the report provisional.
- Continued attempts to use the current environment for a local build remain blocked by unavailable github.com DNS. No source code was changed.


### 2027-01-01: disable unrelated branch CI

- Following the user's instruction, added a branch-specific `branches-ignore` filter for PR #72's investigation branch to eight general CI workflows. ABI check already targets only master. Push workflows already target master/release branches. Normal CI on other branches is unchanged.
- Kept `workflow_dispatch` for maintainers on other refs. No new workflow file was created. No PR #71 changes.
- The changes were committed as separate workflow-file commits because the available GitHub file-update operation commits one file at a time. Final workflow change commit: `5551e316ec3947cc6145b72785c3ec61b5aa5998`.
- Existing runs from before the filters may continue; the connected GitHub operations available here cannot cancel in-flight runs. They are unrelated CI and not part of acceptance evidence.
- The branch still has no dedicated reproduction workflow or build evidence. The standalone build/kernel/QEMU sequence remains the highest-priority task, currently blocked by the inability of this execution environment to resolve github.com.


### 2027-01-01: RFC errata and reproducer source audit

- Followed the RFC Editor's RFC 8260 Errata link; the live query returned no matching errata. Reviewed Section 2.1 and Figure 2: B fragment is implicitly FSN 0, then continuations are FSN 1, 2, etc. This supports the source-level mismatch already recorded.
- Reviewed the complete standalone Makefile, README, launcher, client, native Linux server and decoder. The intended cases are separate fragmentation-only control and two-stream interleaving, with progress record, 64 KiB messages, 4 KiB partial sends, explicit EOR on the final send, bidirectional UDP capture and offline I-DATA decode.
- Identified a launcher portability issue for the planned vanilla guest: it unconditionally requires and executes `modprobe sctp`, although the acceptance plan explicitly builds SCTP into the kernel (`CONFIG_IP_SCTP=y`). A built-in-only guest may not have a loadable module or modprobe database. Before QEMU use, adjust the launcher to detect already available SCTP sysctls and only attempt modprobe when SCTP is not already present; fail clearly if it remains unavailable. This is a source-review finding, not a runtime failure.
- Independent compilation and execution remain unverified because this environment cannot resolve github.com. No pcap or kernel build evidence exists.


### 2027-01-01: correct branch-specific job guards

- Verified that the initial `pull_request.branches-ignore` filter was ineffective for excluding a source branch because GitHub's branch filter applies to the PR base branch. Removed it from the eight workflows.
- Added a job-level `if` guard to all 63 jobs across those eight workflows, checking both `github.head_ref` and `github.ref`. This is the correct source-branch check and also suppresses manual dispatch against the investigation branch.
- Existing workflows remain enabled for other refs; no new workflow file was created. Earlier runs may complete because cancellation is not available through the connected GitHub operations.


### 2027-01-01: built-in SCTP launcher compatibility

- Updated `tools/linux-idata-fsn-repro/run-linux.sh` so a kernel with built-in SCTP is accepted without requiring `modprobe`; the launcher checks for `/proc/sys/net/sctp/udp_port` and `intl_enable` and attempts module loading only if SCTP sysctls are absent.
- The change is required for the planned QEMU kernel configuration (`CONFIG_IP_SCTP=y`). It is not yet runtime-tested. Standalone compilation and execution remain blocked by lack of repository network access in the current environment.


### 2027-01-01: kernel release candidate and network validation

- Checked the official kernel.org release index: mainline 7.4, stable 7.3.11, longterm 6.18.71. Recorded the official mainline tarball/signature URL as a candidate; no checksum claimed because the archive was not downloaded.
- Tested DNS/HTTPS access from the actual build container. Resolution failed for both github.com and www.kernel.org, so neither repository cloning nor kernel source retrieval is possible from this environment. This is the concrete blocker to progressing the independent build here.
- No build or runtime result is claimed. A network-enabled Linux build host is required for the next acceptance step.


## Shallow upstream mainline build path: 2027-01-01

Added `tools/linux-idata-fsn-repro/build-vanilla-kernel.sh` to provide a standalone shell-based preliminary kernel build path:

- Clones the official upstream GitHub mirror, `https://github.com/torvalds/linux.git`, with `--depth=1 --single-branch` from `master`.
- Records the exact upstream commit, kernel version, build host metadata and build timestamp.
- Starts from x86-64 defconfig, enables SCTP as a built-in (`CONFIG_IP_SCTP=y`), and enables the QEMU virtio and 9p options needed by the planned guest/evidence export.
- Builds `bzImage` and preserves the kernel config, System.map, vmlinux, SHA-256 values and build metadata under the selected output directory.
- Refuses to overwrite a dirty existing source checkout. Build dependencies and x86-64 host are checked before work begins.

This script intentionally builds the kernel only. The initramfs/rootfs, guest-side reproducer dependencies, evidence export, QEMU launch and taint/diagnostic capture remain separate tasks. The shallow GitHub checkout is current upstream mainline source, but it is not a signed kernel.org release archive; therefore it is useful for preliminary reproduction and QEMU bring-up, not the final formal acceptance criterion.

Execution status: **not run**. The current execution container still cannot resolve `github.com` and does not have `qemu-system-x86_64` installed. No kernel source was downloaded, no checksum/signature was verified, and no build or QEMU boot is claimed. A network-enabled Linux build host is required to execute the script. No workflow YAML was added and PR #71 was not touched.

### Updated task status

- [x] Add a standalone shallow-clone kernel build script for current upstream mainline.
- [ ] Execute the build script on a network-enabled x86-64 Linux host and inspect the produced config/image.
- [ ] Build the formal kernel.org signed-release source path and verify the detached signature and archive SHA-256.
- [ ] Implement guest rootfs, QEMU TCG launch and evidence capture.


### Build-script review correction: 2027-01-01

A follow-up source review found that reusing an output directory named only by kernel version could leave stale object files when the upstream commit changes without a version-number change. The script now removes its dedicated `build-$VERSION` output directory before configuring/building, ensuring each invocation starts with a clean out-of-tree build. This is a source-level correction; the script remains unexecuted because the current container has no GitHub DNS resolution.


## Workflow trigger correction: 2027-01-01

The earlier trigger refinement was incorrect: the dedicated workflow existed only on the PR branch, so GitHub could not use its PR-only trigger to start the workflow. The subsequent commit `5fe1a45eea099a1a32380f0f9f4c42818b8b5803` also deleted the workflow file, leaving neither automatic nor manual validation available. This was identified by inspecting that commit's actual diff.

Restored `.github/workflows/linux-idata-vanilla-kernel.yml` in commit `501aeb54e616af64b40ee31041bf68479423586c` with:
- one automatic `push` trigger, restricted to `investigation/linux-idata-vanilla-kernel`;
- `workflow_dispatch` retained for manual runs on that same branch;
- a job-level `github.ref` guard for the investigation branch.

A push is generated for each update to the PR source branch, so this provides one dedicated validation run per branch update without a duplicate `pull_request` run. The `pull_request` trigger is intentionally absent. The kernel build, guest preparation, QEMU execution and artifact-upload steps are unchanged. The first run on the restored workflow must still be inspected; workflow restoration is not evidence that the scripts or vanilla-kernel test pass.


## First dedicated Actions run and workflow implementation gap: 2027-01-01

The restored push-only workflow was triggered once for PR #72 head `14f3c97078e661bc7d52c6ef36bd29335ba34e14` (run [53113827386](https://github.com/jasminsehic/usrsctp/actions/runs/53113827386)). Dependency installation succeeded. The kernel build step then failed before downloading any source because the workflow referenced `tools/linux-idata-fsn-repro/build-kernel-org-release.sh`, which was not present in the branch. The guest preparation and QEMU steps were consequently skipped, and the hidden `.idata-ci/` directory had no evidence to upload.

The changed-file audit confirmed that three workflow dependencies were absent: `build-kernel-org-release.sh`, `prepare-qemu-guest.sh`, and `run-qemu-vanilla.sh`; the guest PID 1 script was also absent. This is a real implementation gap, not a kernel or SCTP failure. The current correction adds those four standalone scripts, updates the launcher to preserve both case results and fail if either endpoint or decoding fails, and enables hidden-file upload so the `.idata-ci/` evidence directory is retained. These new scripts remain unexecuted until the next Actions run.

The kernel.org build script obtains the current mainline version from the official releases JSON, downloads the official archive and detached signature, imports Greg Kroah-Hartman's key through kernel.org WKD/key infrastructure, checks the published primary fingerprint, verifies the signature over the decompressed tar stream, records the archive SHA-256, and builds with SCTP and 9p support built in. The guest script uses debootstrap Ubuntu Noble, builds and installs the repository's usrsctp library and standalone endpoints inside the guest rootfs, and creates the initramfs. The QEMU launcher uses TCG only and exports the guest diagnostics and pcap evidence through 9p.

No successful kernel build, QEMU boot, test execution, packet capture, or upstream defect is claimed. The next run must be inspected from its actual logs and artifacts.


## Kernel.org release-index parser correction: 2027-01-01

The next execution, run [53114175768](https://github.com/jasminsehic/usrsctp/actions/runs/53114175768), installed all build dependencies and successfully fetched `https://www.kernel.org/releases.json`, but the kernel source step stopped before downloading the archive. The log showed that the parser expected a top-level `latest_mainline` field. The live kernel.org JSON instead provides a `releases` array whose mainline entry contains `moniker`, `version`, `source`, and `pgp`; `latest_stable` is a separate object. The authoritative JSON confirms this schema and identifies Linux 7.4 as the mainline tarball at the CDN URLs. See https://www.kernel.org/releases.json.

Corrected `build-kernel-org-release.sh` to select the object with `moniker == "mainline"`, validate the version and official HTTPS source/signature URLs, and download the exact URLs published in that entry. The previous run did not download or verify the kernel archive, and did not attempt compilation. Run [53114215656](https://github.com/jasminsehic/usrsctp/actions/runs/53114215656) was queued against the same parser revision and is expected to encounter the same parser failure if it starts; it predates this correction. No kernel or SCTP behavior has yet been tested.


## Kernel.org release parser follow-up: 2027-01-01

A source inspection after run 53114175768 found that the first parser correction was itself malformed: it retained a stale shell block and used the wrong delimiter/escaping. Replaced the release-index extraction with a simpler implementation that writes the version, archive URL and signature URL to separate files, then reads those values without shell-evaluating downloaded metadata. The script now selects the `releases[]` entry with `moniker == "mainline"`, validates the version and HTTPS kernel.org/CDN URLs, and records the exact source and signature URLs in build metadata.

This is a corrective source edit based on inspection of the committed script; it is not yet validated by execution. The current Actions run for commit 9b172baf is queued and uses the earlier malformed parser. The next run on this commit is the first one that can validate this follow-up.


## Guest-rootfs and loopback review: 2027-01-01

While the first corrected kernel.org build is running, a static review of the guest preparation path found two issues to address before the guest stage: the repository copy would also include the hidden `.idata-ci/` kernel source/build tree, needlessly inflating the initramfs, and the initramfs did not explicitly bring the loopback interface up before the client/server test. Updated the guest preparation script to exclude `.idata-ci/` and install `util-linux` for mount/poweroff utilities. Updated guest PID 1 to bring `lo` up before testing and preserve IP-address snapshots with the other diagnostics.

These are source-review corrections, not runtime-verified behavior. The current run 53114988123 is already executing the kernel build using the previous guest script revision; the next run will include these changes.


## Signed kernel build milestone and guest-preparation failure: 2027-01-01

Run [53114988123](https://github.com/jasminsehic/usrsctp/actions/runs/53114988123) completed the official kernel.org source stage successfully:
- Mainline release: Linux 7.4.
- Source archive: `https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.xz`.
- Detached signature: `https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.sign`.
- Signature result: GOOD, verified against Greg Kroah-Hartman's pinned primary fingerprint `647F28654894E3BD457199BE38DBBDC86092693E`.
- Archive SHA-256: `59e4a4492710120c2bbbb4308a230137d40e5c3addfda656ef443153f02c5db6`.
- The unmodified source built successfully and produced `bzImage` and the kernel configuration.

The same run failed immediately in guest preparation with the exact error `E: debootstrap can only run as root`. The Actions runner executes steps as the unprivileged runner account; the workflow had not invoked the rootfs builder through sudo. This is a workflow privilege issue, not a kernel build failure. The run's artifact upload also exposed a packaging problem: it attempted to include the entire hidden `.idata-ci/` tree, including the kernel source/build directories, producing a 1.19 GB artifact and duplicate-path warnings.

Corrected the guest-preparation step to invoke the script through `sudo env` with its paths explicitly passed. Added a root precondition to the script. Narrowed artifact upload to the required kernel metadata/config/image, signature material, initramfs hash/image, and guest evidence directory; the full source/build worktrees and downloaded tarball are not uploaded. The kernel archive SHA, source URL, signer fingerprint and verification output remain preserved. The initramfs now receives a SHA-256 sidecar.

Run [53115814835](https://github.com/jasminsehic/usrsctp/actions/runs/53115814835) started from the previous commit and still has the old non-root guest invocation; its guest step is expected to fail with the same debootstrap error. The next push-triggered run will validate the sudo invocation and narrowed artifact set. No QEMU boot or SCTP traffic capture has occurred yet.


## Workflow privilege correction: 2027-01-01

A review of the committed workflow after the rootfs failure found that the first follow-up commit added a root guard to `prepare-qemu-guest.sh` but did not actually change the workflow invocation to use sudo. Corrected the workflow step to call the script through `sudo env`, explicitly passing `REPO_ROOT`, `ROOTFS` and `INITRD`. This is the required execution context for debootstrap and chroot operations. The immediately preceding run remains on its earlier commit and is not evidence for this correction.


## First QEMU guest test diagnostics: 2027-01-01

Run [53116814418](https://github.com/jasminsehic/usrsctp/actions/runs/53116814418) completed the full kernel build and guest preparation, booted Linux 7.4.0 under QEMU TCG, and passed the guest taint gate (`tainted-before=0`, `tainted-after=0`). The actual single and interleaved cases both failed before association establishment:
- usrsctp client: `usrsctp SCTP setup/send: Invalid argument`;
- native kernel server: `poll for SCTP association: Connection timed out`;
- decoder: zero I-DATA chunks;
- tcpdump: `Couldn't change ownership of savefile`.

The pcap files therefore contain no usable SCTP exchange. This is a reproducer setup/capture failure, not evidence about Linux FSN handling. The guest boot, signed kernel build, rootfs preparation, and taint checks are confirmed working.

Updated the dedicated client to report the exact failing usrsctp socket option or operation rather than a generic setup/send error. Updated the runner to write tcpdump captures to guest-local `/tmp` first and copy them to the 9p evidence share after capture stops; tcpdump cannot change savefile ownership on the 9p share. The next run must identify the rejected client option and verify that the pcap contains the bidirectional association and DATA/I-DATA traffic before any FSN analysis.


## Capture-path and client-diagnostic correction: 2027-01-01

A post-commit source review caught that the first capture-path edit had not replaced the original 9p savefile path, and the client diagnostic strings contained a literal backslash-n. Corrected the runner to capture to `/tmp/linux-idata-fsn-<mode>-<pid>.pcap` and copy the completed file into the evidence share after tcpdump exits. Corrected the client diagnostic strings to emit normal line endings. These are source-level corrections to the previous commit; the run 53116814418 evidence predates them.


## Local capture filename cleanup: 2027-01-01

Simplified the temporary pcap filename to `/tmp/linux-idata-fsn-$mode.pcap`. The cases run sequentially and have distinct mode names, so a PID suffix is unnecessary. This avoids shell-expansion ambiguity and preserves the local-file capture/copy behavior.


## usrsctp I-DATA option-ordering failure: 2027-01-01

Run [53119000686](https://github.com/jasminsehic/usrsctp/actions/runs/53119000686) confirmed the guest-local pcap capture path works, but both cases still stopped before association establishment. The client diagnostic isolated the failure to `SCTP_INTERLEAVING_SUPPORTED` returning `EINVAL`. The kernel server remained ready and timed out waiting for an association; tcpdump reported zero packets, so there is still no SCTP wire sequence to analyze.

Inspection of the repository's own `usrsctplib/netinet/sctp_usrreq.c` showed why: the usrsctp `SCTP_INTERLEAVING_SUPPORTED` set-option handler rejects enabling I-DATA unless both fragment interleaving and stream interleaving flags are already enabled. Those flags are set by `SCTP_FRAGMENT_INTERLEAVE = 2`. The client had enabled `SCTP_INTERLEAVING_SUPPORTED` before setting `SCTP_FRAGMENT_INTERLEAVE`, unlike the required usrsctp option ordering. Reordered the dedicated client setup to set fragment interleaving to level 2 first, then enable I-DATA. This changes only the investigation client, not the main usrsctp implementation.

The next run must confirm the option sequence succeeds, the association forms, and tcpdump records bidirectional UDP-encapsulated SCTP before interpreting the decoder output.


## Latest vanilla-kernel run and evidence review: 2027-01-01

Reviewed PR #72 head `e9245bf5c4db76ff51807d3afc13fc48bb98d8d1`, its commit diff, dedicated workflow run [53120784728](https://github.com/jasminsehic/usrsctp/actions/runs/53120784728), the complete job log, and uploaded artifact `linux-idata-run16.zip` (artifact ID `18394895890`, 370,751,573 bytes).

### CI and kernel validation status

- The dedicated push trigger fired exactly once for this branch update. The ordinary PR workflows were skipped by their investigation-branch guards as intended; there is no duplicate push/PR kernel run.
- Dependency installation, official kernel.org source build, guest preparation, QEMU boot and evidence upload all completed.
- The source was unmodified Linux 7.4. The official archive was `https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.xz`, with detached signature `https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.sign`. GPG reported a valid signature tied to Greg Kroah-Hartman's pinned primary fingerprint `647F28654894E3BD457199BE38DBBDC86092693E`. Archive SHA-256: `59e4a4492710120c2bbbb4308a230137d40e5c3addfda656ef443153f02c5db6`.
- QEMU TCG booted the guest. Guest taint was zero before and after the tests. The native Linux server and usrsctp client established associations and exchanged the progress record, so the earlier socket-option and tcpdump setup failures are resolved.
- The test step failed in both cases. This is a real receive-path observation, not a successful acceptance run.

### Packet evidence

- **Single case:** the pcap contains 46 I-DATA chunks for SID 2, MID 0. The first chunk has B=1/E=0 and PPID 21321; the next continuation has FSN 1. Continuation FSNs are contiguous through FSN 45, whose chunk has E=1. Summed user payload is exactly 65,536 bytes. The progress record on SID 1 was received and echoed, but the native Linux server did not receive a completed SID 2 message and timed out. The client later reported association loss after the server closed.
- **Interleaved case:** the pcap contains I-DATA traffic for SID 2 and SID 3 with their TSNs interleaved. Both streams begin with B fragments and continuation fragments; neither has a captured E fragment before the run stalls. The native server logged only the first partial-delivery data for SID 2 (1,400 bytes) and SID 3 (1,440 bytes), then timed out. This is evidence of actual interleaved traffic and incomplete delivery, but it is not yet a complete two-message FSN sequence.
- The repository decoder produced nonempty CSV output (49 lines for the single capture and 85 lines for the interleaved capture, including each CSV header). A separate raw-pcap parser review also confirmed the single-case FSN 1..45 sequence and the interleaved stream/TSN pattern. Wireshark/tshark independent dissection is still pending; it is now added as a CI verification step.
- The capture demonstrates that the complete single-message sequence was emitted on the wire. It does not by itself prove the kernel's internal reason for not delivering it. Compare the exact kernel 7.4 receive path with RFC 8260 §2.1 and independently dissect the same pcap before making a defect claim.

### Non-test infrastructure issues found

- Guest shutdown called `poweroff`, but that command was absent. PID 1 then exited and Linux panicked with “Attempted to kill init”. This happened after the evidence and post-test taint snapshot had been written; it is a guest cleanup defect, not an SCTP result. Add and verify the static BusyBox poweroff applet and keep PID 1 alive if shutdown fails.
- The artifact is 370.8 MB because `guest-initramfs.cpio.gz` alone is 355.4 MB. Inspection of the ZIP showed the guest rootfs retained `/tmp/usrsctp-build` compiler intermediates and apt package indexes/cache. The workflow does not upload `vmlinux`; the previous suspicion that vmlinux caused the artifact size was incorrect. Remove build intermediates and package caches before creating the initramfs.
- The native server's receive timeout is 45 seconds although the guest loopback workload should complete much sooner. Reduce it to 30 seconds to shorten failure cycles without changing message sizes or fragment behavior.

### Updated task status

| Task | Status |
|---|---|
| Official kernel.org archive and signature verification | PASS: Linux 7.4, pinned signing-key fingerprint and SHA-256 recorded |
| Unmodified kernel build and QEMU TCG boot | PASS |
| Native Linux server and usrsctp client in guest | PASS: association and progress exchange observed |
| Zero-taint checks | PASS: before=0, after=0 |
| Full bidirectional packet capture | PASS: both pcap files contain SCTP/I-DATA |
| Single-case I-DATA sequence | Preliminary evidence: complete 64 KiB message, FSN 1..45 and E=1 on wire; no completed receive at server |
| Interleaved I-DATA sequence | Partial evidence: both streams interleave; E fragments not captured |
| Repository decoder | PASS: nonempty CSV; independent raw-pcap review completed |
| Wireshark/tshark independent dissection | Pending next run |
| Clean QEMU shutdown | Fix in progress |
| Compact evidence artifact | Fix in progress |
| Repeat vanilla-kernel run after cleanup/dissection fixes | Pending |
| Confirmed FSN defect and upstream report | Not established; do not report yet |

### Implementation changes for the next run

- Install `busybox-static`, verify its `poweroff` applet, and use it for guest shutdown with a PID-1-safe fallback.
- Delete the guest's usrsctp CMake build tree and apt caches before packaging the initramfs.
- Reduce the native server's receive timeout from 45 to 30 seconds.
- Add `tshark` to the existing approved workflow and save verbose independent SCTP/I-DATA dissections beside each pcap. Do not rely on the custom CSV decoder alone.
- Stop copying `vmlinux` into the kernel output directory; it is not a required report artifact (and was not included in the oversized ZIP).

The next run should first confirm the artifact is materially smaller, the guest shuts down without PID-1 panic, and tshark identifies I-DATA and FSN fields. Then repeat the same workload and inspect both packet captures. Do not change the client workload or kernel source while validating these infrastructure corrections.

### Commit log

- Fix QEMU guest shutdown, trim initramfs, and add independent tshark evidence.


## Follow-up static review correction: 2027-01-01

Before run 17 completed, a diff review of commit `71f6d948cff7c64dd60674d9d40ec6297f9c94b4` found two omissions in that commit:

- The guest shutdown helper's secondary `poweroff` fallback had accidentally become a recursive call to `shutdown_guest`. The BusyBox poweroff applet is installed and checked, so the primary path should normally work, but the fallback must still invoke `poweroff -f` directly.
- The validation plan described tshark verification as added, but the workflow edit had only made apt noninteractive; it did not actually install tshark or run the independent dissection step.

Corrected both in this follow-up. The workflow now installs tshark noninteractively and, whenever pcaps exist, runs the Wireshark SCTP dissector with UDP ports 9899 and 9900 explicitly decoded as SCTP. It saves verbose dissections beside each pcap and requires the output to identify I-DATA and FSN fields. This independent check remains unverified until its Actions step runs.

### Commit log

- Correct the guest shutdown fallback and actually enable tshark packet dissection in CI.


## Run 18: clean shutdown and independent dissector label correction: 2027-01-01

Run [53126095994](https://github.com/jasminsehic/usrsctp/actions/runs/53126095994) used head `b3d85dbb149b68fc1b85e13c4850b5132a650735` and completed all steps. Kernel build and guest preparation passed. The QEMU guest shut down cleanly; the prior PID-1 panic is gone. Taint remained zero before and after testing. The SCTP receive behavior is unchanged: both client/server cases failed after the progress exchange, and the single-message capture again contains the complete fragmented message on the wire without completed delivery to the native server.

The artifact fell from 370,751,573 bytes in run 16 to 219,284,664 bytes in run 18. The initramfs is still 203,905,307 bytes. A newc archive inspection showed that the remaining largest files are the guest compiler toolchain and CMake binaries (GCC `cc1`/`cc1plus`, LTO tools, CMake/CTest/CPack), plus apt cache metadata. These packages are needed only while building the client/server in guest preparation; the resulting executables are already present in the initramfs. The next change removes those build-only packages after compilation, removes apt cache metadata and the unused static usrsctp archive, and makes the runtime launcher invoke `make` only if either prebuilt executable is absent.

The tshark step successfully produced a verbose single-case decode. Wireshark labels the chunk `I_DATA` (underscore), not `I-DATA` (hyphen); the step's first grep therefore failed before reaching the interleaved pcap. The verbose decode explicitly contains the I_DATA chunk type, TSN, SID, MID and Fragment Sequence Number (FSN 1 on the first continuation). This is genuine independent dissector evidence for the single capture, but the automated step remains failed until the label check is corrected and both pcaps are processed. The next workflow change accepts both `I_DATA` and `I-DATA` spellings.

### Run 18 status

| Item | Result |
|---|---|
| Official signed Linux 7.4 build | PASS |
| Guest rootfs preparation | PASS |
| QEMU TCG boot | PASS |
| Guest taint before/after | PASS: 0 / 0 |
| SCTP association and progress echo | PASS |
| Single/interleaved application message completion | FAIL: same receive behavior as run 16 |
| Clean guest shutdown | PASS: no PID-1 panic |
| Repository packet decoder | PASS: CSV generated for both captures |
| tshark single-case dissection | Dissection succeeded; CI grep failed on I_DATA spelling |
| tshark interleaved dissection | Not reached because the first-case grep stopped the step |
| Artifact size | 219,284,664 bytes; initramfs 203,905,307 bytes |
| Confirmed upstream FSN defect | Not yet established |

### Next actions

1. Correct the tshark label check and ensure both capture files are independently dissected.
2. Remove build-only packages and apt cache metadata after the guest executables are built; preserve the prebuilt binaries and runtime dependencies.
3. Re-run the workflow and inspect both tshark verbose outputs, pcap sequences, taint and shutdown state.
4. Compare the actual Linux 7.4 receive-side FSN expectation with the decoded wire sequence and RFC 8260 §2.1 before deciding whether a kernel defect is demonstrated.

### Commit log

- Reduce the guest image to runtime dependencies and accept Wireshark's I_DATA label.


## Run 19: compact initramfs; executable-mode regression found: 2027-01-01

Run [53127778468](https://github.com/jasminsehic/usrsctp/actions/runs/53127778468) completed the official Linux 7.4 build and guest preparation. The initramfs fell from 203,905,307 bytes in run 18 to 76,406,754 bytes; the complete artifact fell from 219,284,664 bytes to 92,296,756 bytes. Removing the compiler toolchain and build-only packages worked.

The test did not start. The guest log is explicit: `/init: 62: ./run-linux.sh: Permission denied`, and `guest-result.txt` records `test_exit=126`. The previous commit recreated the modified `run-linux.sh` Git tree entry with mode `100644`, losing its executable bit. Restore mode `100755`. The package purge also removed `libsctp1`, which is a runtime dependency of the native kernel SCTP server linked with `-lsctp`; retain `libsctp1` explicitly in the guest package set while purging `libsctp-dev`.

The Wireshark step reported success in run 19 only because no pcaps existed and both cases were skipped. This is not a successful independent dissection. Run 18's saved single-case verbose output did independently decode the chunk as `I_DATA` and showed TSN, SID, MID and FSN; the automated step failed only because it searched for `I-DATA`. The corrected `I[-_]DATA` pattern is in run 19's workflow, but it still needs a run with actual pcaps.

### Run 19 status

| Item | Result |
|---|---|
| Official signed Linux 7.4 build | PASS |
| Guest rootfs preparation and executable compilation | PASS |
| Runtime image size reduction | PASS: initramfs 76.4 MB |
| QEMU TCG boot and zero-taint checks | PASS: taint before/after 0 / 0 |
| Guest shutdown | PASS |
| Test launcher execution | BLOCKED: executable bit lost on run-linux.sh (exit 126) |
| Native SCTP runtime library | Additional packaging issue found: retain libsctp1 |
| Packet captures | None; workload did not start |
| tshark step | SKIPPED both captures; no independent check in this run |
| FSN defect conclusion | No new evidence; not established |

### Corrective action

- Restore `tools/linux-idata-fsn-repro/run-linux.sh` to Git mode `100755`.
- Keep the `libsctp1` runtime package while removing the development package and compiler toolchain.
- Re-run and verify that both endpoint binaries execute, both pcaps are created, tshark processes both captures, the guest shuts down cleanly, and the artifact remains compact.

### Commit log

- Restore the guest launcher executable mode and retain the SCTP runtime library after package cleanup.


## Run 20: executable mode restored; runtime preflight still required make: 2027-01-01

Run [53129687103](https://github.com/jasminsehic/usrsctp/actions/runs/53129687103) used head `7a19309edbfac2bc0e377a66c22b2f6f5381a695`. The signed Linux 7.4 build, guest preparation and QEMU boot succeeded. The run-linux.sh executable mode was restored and the `libsctp1` runtime package was retained. The guest taint checks were zero and shutdown was clean.

The test still stopped before creating a pcap. The console reports `Missing command: make`. Although the launcher now calls make only when either prebuilt endpoint binary is missing, its initial dependency check still unconditionally required make. Remove make from that preflight list. In the guest, both binaries are compiled during preparation, so runtime make is not needed. Keep the conditional fallback for manual use on hosts where the binaries have not been built.

The artifact remains compact at 92,299,252 bytes; initramfs is 76,418,128 bytes. The package purge and runtime library retention are therefore working. The tshark step skipped both captures because the workload did not start; it did not perform independent dissection in this run.

### Run 20 status

| Item | Result |
|---|---|
| Official signed Linux 7.4 build | PASS |
| Guest build and package cleanup | PASS |
| QEMU TCG boot | PASS |
| Taint before/after | PASS: 0 / 0 |
| Clean shutdown | PASS |
| Executable launcher mode | PASS |
| SCTP runtime library | PASS: libsctp1 retained |
| Launcher dependency preflight | BLOCKED: still required removed make command |
| Packet capture and tshark | SKIPPED: workload did not start |
| Artifact | 92,299,252 bytes; initramfs 76,418,128 bytes |
| Kernel FSN behavior | No new packet evidence |

### Corrective action

Remove `make` from the launcher's unconditional command dependency list. Keep its conditional `make -C` only when either endpoint binary is absent. Re-run the same guest and inspect the actual packet captures and both tshark outputs.

### Commit log

- Remove the unnecessary runtime make preflight after build tools are purged from the guest.


## Run 21: end-to-end captures and independent Wireshark decode: 2027-01-01

Run [53131295241](https://github.com/jasminsehic/usrsctp/actions/runs/53131295241) used commit `f42790672b40a7eb1b0c706a34d524ab406e959e`. The previously missing `make` preflight dependency is fixed. Both test modes executed, both captures were produced, both captures were independently dissected by tshark, and QEMU shut down cleanly. The job's sole failing step is the expected test-validation step because neither complete application message was delivered. This is the first run where the full test and packet evidence pipeline has executed successfully end-to-end.

### Run 21 validation results

- Official kernel.org Linux 7.4 archive/signature verification and build: PASS.
- Guest userspace and both endpoint binaries: PASS.
- QEMU TCG boot: PASS.
- Guest taint before and after: `0` / `0`.
- Native kernel SCTP server and usrsctp client association: PASS. Wireshark confirms I-DATA (chunk type 64) was advertised in both Supported Extensions parameters.
- Packet capture: PASS, bidirectional SCTP handshake, SACKs, I-DATA and progress echo are present.
- Wireshark/tshark: PASS for both captures. Verbose dissections saved at `evidence/test-evidence/{single,interleaved}/tshark-verbose.txt`.
- Guest shutdown: PASS.
- Evidence artifact: 92,365,358 bytes (about 88.1 MiB), down from 370,751,573 bytes in run 16.

### Independent I-DATA decode

Wireshark decoded the following (TSNs are shown as Wireshark's association-relative values):

- Single: SID 2, MID 0 has one beginning fragment and 45 continuation fragments. First continuation is FSN 1; subsequent FSNs are contiguous through FSN 45. The last continuation is decoded as the last segment. The B/E semantics and exact 65,536-byte total are consistent with the client workload. There are 46 SID 2 chunks. The separate progress message on SID 1 is received and echoed.
- Interleaved: SID 2 and SID 3 each begin with a B fragment; continuation fragments have FSNs starting at 1. TSNs alternate between the streams. Wireshark sees 40 SID 2 I-DATA chunks and 42 SID 3 chunks (the latter count includes repeated TSN/FSN retransmissions). Neither stream has an E fragment in the captured interval. The native server reports partial delivery for the first fragment on each stream (1,400 and 1,440 bytes) and then times out.
- In both modes, the native server receives the progress message but not the completed large message. The client reports the association was lost after the server-side timeout. Do not infer the cause from timeout alone; the following source comparison is the relevant evidence.

### Linux 7.4 source comparison and FSN hypothesis

The exact source tag used by the run is available at:

- [Linux v7.4 sender: net/sctp/stream_interleave.c, sctp_chunk_assign_mid()](https://github.com/torvalds/linux/blob/v7.4/net/sctp/stream_interleave.c#L48-L84). It initializes `cfsn = 0` and assigns that value to the first non-B I-DATA fragment at line 72.
- [Linux v7.4 ordered reassembly: sctp_intl_retrieve_ordered()](https://github.com/torvalds/linux/blob/v7.4/net/sctp/stream_interleave.c#L257-L345). It sets `next_fsn = 0` when it encounters the B fragment (lines 288-297), then accepts a middle fragment only when `cevent->fsn == next_fsn` (lines 300-311). Consequently, the receiver expects FSN 0 for the first non-B fragment.
- [Linux v7.4 generic reassembly path](https://github.com/torvalds/linux/blob/v7.4/net/sctp/stream_interleave.c#L348-L370) stores the I-DATA event and invokes the reassembly routine.
- [usrsctp sender](https://github.com/sctplab/usrsctp/blob/master/usrsctplib/netinet/sctp_output.c#L8258-L8275) writes PPID for the B fragment while `sp->fsn == 0`, increments the counter for that fragment, and therefore emits FSN 1 for the first non-B fragment. This agrees with the run-21 tshark decode.
- [RFC 8260 §2.1](https://www.rfc-editor.org/rfc/rfc8260.html#section-2.1), lines corresponding to the PPID/FSN field, says the B fragment's FSN is implicitly 0 and that non-B fragments carry the FSN used to enumerate fragments starting from 0. Read together, the B fragment occupies FSN 0, so the first non-B fragment is expected to carry FSN 1. RFC 8260 §2.2.3 requires reassembly by FSN, not TSN.

This yields a direct explanation for the observed failure: the wire has FSN 1 on the first continuation, while Linux v7.4's ordered reassembly path starts `next_fsn` at 0 and rejects that fragment as the next contiguous piece. Linux's sender-side counter also appears to emit FSN 0 for its first continuation, matching its receiver but differing from the RFC interpretation and usrsctp. This is now a strong, source-correlated candidate defect, not merely a timeout hypothesis.

The RFC Editor's live errata search for RFC 8260 returned **no matching errata** on 2027-01-01. The errata check should be repeated before any eventual report. The wording should still be quoted precisely in the maintainer report because the counter initialization difference is central to the finding.

### Run 21 status table

| Task | Status |
|---|---|
| Official kernel.org source and signature verification | PASS |
| Unmodified Linux 7.4 build and QEMU TCG boot | PASS |
| Native Linux SCTP server and usrsctp client in guest | PASS |
| Zero-taint checks before/after | PASS: 0 / 0 |
| Association and I-DATA negotiation | PASS: tshark confirms I_DATA in Supported Extensions |
| Full bidirectional packet capture | PASS |
| Wireshark I-DATA/FSN decode for both cases | PASS |
| Single 64 KiB message: B + FSN 1..45 + E on wire | PASS: sender output conforms to the interpretation above |
| Linux native receiver completes single message | FAIL: only progress message delivered |
| Interleaved streams appear on wire | PASS: SID 2/SID 3 TSNs interleave |
| Both interleaved messages complete | Not reached: no E chunks captured before timeout |
| Guest shutdown and evidence upload | PASS |
| Artifact size reduction | PASS: 92.4 MB |
| Likely Linux FSN off-by-one mismatch | Strongly supported by packet and source comparison; targeted confirmation still pending |
| Final upstream defect conclusion/report | Pending targeted cross-checks, Lore/MAINTAINERS/get_maintainer review |

### Next work

1. Add a narrowly scoped test that demonstrates the receiver's FSN boundary directly, without changing the main usrsctp implementation or altering the existing workload. Ideally compare a valid FSN 1 continuation against an FSN 0 continuation while keeping all other fields identical, and record whether Linux reassembles each.
2. Determine whether the Linux sender's FSN 0 output can be captured with a Linux-to-usrsctp direction test, or validate the sender counter directly with a small isolated Linux sender case. This distinguishes a receive-only issue from a symmetric Linux sender/receiver numbering convention.
3. Search Lore archives for existing discussion/fixes concerning Linux SCTP I-DATA FSN numbering; inspect current Linux `MAINTAINERS`; run `scripts/get_maintainer.pl` from the exact source tree before preparing recipients.
4. Check whether this is a regression and whether a git bisect is justified. The current evidence only establishes behavior in the tested upstream v7.4 release, not the first affected commit.
5. Preserve the current run-21 artifact as the baseline; do not change kernel source or the client workload until the targeted FSN cross-check is designed and documented.

### Commit log

- Record run 21 packet-level results, Wireshark validation, and Linux/RFC FSN source comparison.


## Standards, Lore and regression review: 2027-01-01

### RFC 8260 errata

The RFC Editor's current errata search for RFC 8260 returned no matching errata. Section 2.1 says the B fragment's PPID/FSN field is PPID and its FSN is implicitly zero; a non-B fragment carries the FSN. The first continuation therefore has FSN 1. Recheck the live errata page before any submission.

### Lore search

Searched Lore-indexed results for Linux SCTP I-DATA FSN numbering, next_fsn, and stream_interleave. No existing report or patch specifically matching the zero-versus-one continuation-FSN mismatch was found. The search did surface adjacent 2026 I-DATA reassembly work:
- Tim Budding's October 2026 series on purging abandoned I-DATA fragments by stream/MID rather than TSN: https://lists.openwall.net/linux-kernel/2026/10/24/493. This concerns I-FORWARD-TSN queue cleanup, not FSN numbering.
- Austin Schuh's December 2026 series on late fragments, abandoned messages and partial delivery: https://lore.landau.one/lkml/20261226231437.304988-2-austin.linux%40gmail.com/ and https://lore-kernel.gnuweeb.org/all/20261226231437.304988-6-austin.linux%40gmail.com/. These concern I-FORWARD-TSN/partial-delivery handling, not the continuation-FSN counter mismatch.
These related reports establish active maintenance of I-DATA receive paths but do not explain or fix the mismatch found here.

### MAINTAINERS

The Linux v7.4 MAINTAINERS entry SCTP PROTOCOL lists:
- Marcelo Ricardo Leitner <marcelo.leitner@gmail.com>
- Xin Long <lucien.xin@gmail.com>
- Mailing list: linux-sctp@vger.kernel.org
- Status: Maintained
- Files: net/sctp/, include/net/sctp/, and SCTP headers/documentation.

The required scripts/get_maintainer.pl invocation against net/sctp/stream_interleave.c is still pending and must be completed before the report is finalized.

### Regression and bisect decision

The relevant sender and receiver counter logic is not a recent change. The complete stream_interleave.c implementation containing cfsn = 0, the sender assignment of the first non-B fragment, and receiver-side next_fsn = 0 reassembly expectation is already present in commit bd4d627dbd5adb8130d5c54a4135d89f45e41905 (2017-12-08), titled sctp: implement ulpevent_data for sctp_stream_interleave. It is therefore a longstanding implementation behavior, not a newly introduced regression in the current 7.4 release. A bisect is not presently justified. If a later history review identifies a later change that altered the sequence or made a previously working path fail, revisit that decision.

### Updated completion gates

| Task | Status |
|---|---|
| Vanilla Linux 7.4 reproduction in QEMU TCG | PASS: test behavior and packet evidence preserved |
| Complete single-message FSN sequence independently decoded | PASS: B, FSN 1..45, E |
| Two-stream interleaving independently decoded | PASS: SID 2/SID 3 TSNs interleave; no E before timeout |
| RFC 8260 §2.1 comparison | PASS: B is implicit FSN 0; first continuation is 1 |
| RFC 8260 errata search | PASS: no matching errata found |
| Linux v7.4 sender/receiver source comparison | PASS: both use/expect first continuation FSN 0 |
| usrsctp/FreeBSD source comparison | PASS: first continuation FSN 1; FreeBSD rejects non-B FSN 0 |
| Lore search for same FSN mismatch | No matching prior report found; adjacent I-FORWARD-TSN fixes recorded |
| Regression assessment | Likely longstanding since 2017; bisect not justified on current evidence |
| Current MAINTAINERS review | PASS: Marcelo Ricardo Leitner, Xin Long, linux-sctp@vger.kernel.org |
| scripts/get_maintainer.pl on affected file | Pending |
| Targeted FSN 0-versus-1 boundary test | Pending |
| Final maintainer report | Pending; draft only, no contact sent |

### Commit log

- Correct the FreeBSD FSN description and update investigation/report drafts with run 21, RFC errata, Lore and regression findings.


## Run 22: repeat confirmation and maintainer-script automation: 2027-01-01

Run [53134847515](https://github.com/jasminsehic/usrsctp/actions/runs/53134847515) used the same reproducer/runtime code as run 21; the only preceding branch changes were documentation corrections and the run-21 evidence record. Kernel build and signature verification, guest preparation, QEMU TCG boot, both captures, tshark dissection, artifact upload and clean guest shutdown all passed. The validation step failed only because the native Linux server did not receive complete application messages. Guest taint remained 0 before and after.

Run 22 is a repeat confirmation with slightly different fragmentation packetization:

- Single case: SID 2/MID 0 carries 65,536 payload bytes in 47 I-DATA chunks: one B fragment, 46 continuation fragments with FSNs 1..46, and the final E fragment. The server receives and echoes the 20-byte progress record on SID 1, but never receives the complete SID 2 message.
- Interleaved case: TSNs for SID 2 and SID 3 interleave. SID 2 has continuation FSNs 1..39; SID 3 has continuation FSNs starting at 1 (with retransmissions in the capture). Neither stream has an E fragment before the test timeout. The server receives partial-delivery callbacks for 1,400 bytes on SID 2 and 1,440 bytes on SID 3, but no completed messages.
- Wireshark/tshark independently decoded I-DATA and FSN fields in both captures. Both peers advertise I_DATA in Supported Extensions.
- QEMU reports TCG, exit status 0, and a normal power-down sequence; there is no PID-1 panic.
- Artifact ID: 18399863283; ZIP size 92,369,578 bytes; SHA-256 digest 704603229380ff3478271f307507a608bc06be9c60c3c03c65ae87de33a50203.

The repeat makes the single-message failure reproducible across two clean QEMU runs, with the same B/FSN/E interpretation and different fragment counts. The run-21 artifact remains the baseline; run 22 adds a repeat.

### Maintainer script

Added a step to the existing approved workflow to run the kernel's own scripts/get_maintainer.pl from the extracted Linux 7.4 source tree against net/sctp/stream_interleave.c and preserve the output as .idata-ci/evidence/get-maintainer.txt. This exact-source invocation is pending its first Actions run. It does not send mail or contact anyone.

### Updated completion gates

| Task | Status |
|---|---|
| Official Linux 7.4 kernel.org source/signature/build | PASS: repeated |
| QEMU TCG boot and clean shutdown | PASS: repeated |
| Taint before/after | PASS: 0 / 0 |
| Native Linux server and usrsctp client in guest | PASS: associations and progress exchange |
| Single-message 64 KiB wire sequence | PASS: repeated, B + FSN 1..45 in run 21; B + FSN 1..46 in run 22; E present |
| Linux receiver delivers completed single message | FAIL: repeated; only progress message delivered |
| Two-stream interleaved wire traffic | PASS: repeated; no E fragments captured before timeout |
| tshark independent decode | PASS: both pcaps in both runs |
| Lore/RFC errata/MAINTAINERS review | PASS: no same-FSN report found, no RFC errata, current SCTP maintainers identified |
| Regression/bisect assessment | PASS: mismatch present in initial 2017 implementation; no recent regression identified, bisect not justified |
| scripts/get_maintainer.pl exact-source output | Pending next CI run |
| Optional FSN 0-vs-1 targeted test | Optional; not needed to meet reproduction acceptance criteria |
| Final plain-text report | Draft only; no external contact |

### Commit log

- Add exact-source get_maintainer.pl evidence to the existing workflow and record the run-22 repeat confirmation.


## Final progress snapshot: 2027-01-01

### Acceptance criteria

| Acceptance criterion | Final status |
|---|---|
| Unmodified official kernel.org mainline source archive | PASS: Linux 7.4 |
| Detached signature and SHA-256 verification | PASS: pinned Greg Kroah-Hartman fingerprint and archive digest recorded |
| Build kernel on CI host, not use host kernel as test kernel | PASS |
| Boot built kernel in disposable QEMU guest | PASS: QEMU TCG |
| Run native Linux SCTP server and usrsctp client inside guest | PASS |
| Guest taint zero before testing | PASS: 0 |
| Guest taint zero after testing | PASS: 0 |
| Reproduce failure on vanilla kernel | PASS: single 64 KiB fragmented message is not delivered; reproduced in runs 21, 22 and 25 |
| Full bidirectional SCTP traffic capture | PASS: both single and interleaved pcaps |
| Independent I-DATA field dissection | PASS: tshark in all three runs |
| Preserve kernel, userspace, network, test and host diagnostics | PASS: artifact bundle includes required files |
| Interleaved multi-stream wire behavior | PASS: SID 2/SID 3 TSNs interleave; no E fragments before timeout |
| Complete interleaved-message reassembly failure proof | Not claimed: interleaved captures end before E; the single-message case is the decisive completed wire sequence |
| Exact-source scripts/get_maintainer.pl output | PASS: artifact 18399999061 |
| Plain-text maintainer report draft | PASS: docs/linux-idata-fsn-defect-report.txt |

### Final technical disposition

The standalone vanilla-kernel reproduction is complete. On Linux 7.4, the complete 65,536-byte usrsctp I-DATA message appears on the wire with B, continuation FSNs starting at 1, and E. The native Linux SCTP receiver does not deliver the completed message. The Linux 7.4 sender assigns FSN 0 to its first non-B fragment, and the Linux ordered receiver expects FSN 0 after B. usrsctp and FreeBSD use FSN 1 for the first continuation; RFC 8260 §2.1 defines B as implicit FSN 0. This is a strongly supported, reproducible Linux I-DATA continuation-FSN interoperability defect.

The mismatch is present in the initial Linux I-DATA reassembly implementation from 2017-12-08. No recent regression has been identified, so a bisect is not warranted on current evidence. A synthetic FSN 0-versus-1 injection test would add confidence but is optional to the completed vanilla reproduction and packet evidence.

### Latest CI state

- Run 25: kernel build, exact-source maintainer lookup, guest preparation, QEMU boot, tshark dissection and artifact upload all succeeded.
- The guest validation step exits nonzero because the reproduced SCTP message is not delivered. This is the test result under investigation, not a kernel build or evidence-pipeline failure.
- The normal CMake, integration, static-analysis and build workflows were skipped by their investigation-branch guards. The dedicated push-triggered vanilla-kernel workflow ran once for the update; no duplicate PR-triggered kernel build ran.
- PR #72 remains open and unmerged. PR #71 and its branch were not modified.

### Reporting boundary

The plain-text report is a draft only. Candidate recipients were resolved by the exact kernel source's scripts/get_maintainer.pl and recorded in artifact 18399999061. No email, Lore post, GitHub issue, comment or other maintainer contact has been sent. Do not send without explicit authorization.

### Commit log

- Record final acceptance status, exact-source recipient lookup and report-draft completion.
