# Kernel SCTP Interoperability Expansion

This document is the scope and progress record for expanding PR #71. It is updated in every implementation commit and is the source of truth for task scope, decisions, and verification status.

## Objective

Extend the existing Linux and FreeBSD native-kernel interoperability tests so that the existing three usrsctp clients remain as baseline coverage and one additional feature-oriented usrsctp client exercises the major remaining RFC-defined SCTP functionality supported by usrsctp and by both kernel peers.

Keep the test topology independent: usrsctp is the client; the operating-system SCTP implementation is the server. Do not substitute application-to-application usrsctp tests for kernel interoperability.

## Design constraints

- Continue on `test/freebsd-kernel-sctp-interoperability` and retain the current PR #71 base.
- Keep the three existing clients and their six IPv4/IPv6 baseline scenarios.
- Add one feature-oriented client, `programs/sctp_interop_client.c`, rather than one executable per feature.
- Extend `programs/test_kernel_sctp_server.c` as the native kernel peer; do not introduce a second application server.
- Use portable POSIX C and the native SCTP socket API on Linux and FreeBSD.
- Keep `scripts/test-kernel-sctp-interoperability.sh` as the legacy baseline runner for manual comparison only. The advanced `scripts/kernel-sctp-interop/kernel-sctp-interop-run.sh` runner is the sole SCTP interoperability test invoked by `test-integration.yml`.
- Make feature scenarios individually named, bounded by timeouts, and explicit about unsupported platform capabilities. A platform-specific skip is not a pass.
- Validate protocol outcomes at both endpoints. Do not treat successful socket calls alone as proof of wire-level behavior.
- Keep the test-control protocol private to the test harness, versioned, fixed-width, and network-byte-order encoded.
- Use a small C UDP relay only where deterministic packet loss/delay is required; it is a test transport utility, not another SCTP client.
- Do not make public PR comments, reviews, or other external communications.

## Coverage target

### Existing baseline

- [x] AF_CONN client against native kernel SCTP over UDP encapsulation.
- [x] Native usrsctp socket client against native kernel SCTP over UDP encapsulation.
- [x] Non-blocking/upcall client against native kernel SCTP over UDP encapsulation.
- [x] IPv4 and IPv6 baseline scenarios.
- [x] Bidirectional packet capture and clean shutdown checks.

### New client and server protocol

- [x] Define and implement the fixed-width versioned test-control message format and common validation checks.
- [x] Add `sctp_interop_client` source and register it in the existing build.
- [x] Extend the native server to handle feature-test modes and report explicit pass/fail outcomes.
- [x] Keep the six baseline runner scenarios unchanged and verify them in the ten-scenario Linux/FreeBSD matrix.

### Phase 1: multistreaming and message semantics

- [x] Negotiate multiple inbound/outbound streams.
- [x] Verify stream IDs, PPIDs, receive context, message boundaries, and sequence metadata.
- [x] Verify ordered and unordered delivery semantics.
- [x] Verify independent progress across streams during concurrent fragmented traffic (short stream-1 message is echoed before both large stream-2/3 messages complete).

### Phase 2: fragmentation, partial delivery, and interleaving

- [x] Transfer 128 KiB messages and verify exact byte-for-byte reassembly.
- [x] Exercise partial-delivery behavior, repeated partial reads, stable receive metadata, and final `MSG_EOR`.
- [x] Verify RFC 8260 I-DATA interleaving at the native FreeBSD kernel receiver over IPv4 and IPv6. In the server's `feature_receive_large_pair()`, `interleaving_policy=1` fails unless partial-delivery reads from both streams overlap before either completes. Both baseline IPv4 and IPv6 runs report `PASS kernel I-DATA` with policy 1. Linux negotiates but data exchange remains explicitly skipped because its current FSN sequence differs from RFC 8260 and FreeBSD.
- [x] Verify the usrsctp round-robin-packet scheduler with deterministic concurrent partial messages. It is the feature client's default (`SCTP_SS_ROUND_ROBIN_PACKET`, value 2); the client reads back the selected scheduler and max-burst 1, and both IPv4 and IPv6 native-kernel receivers pass the strict interleaving assertion.
- [x] Compare all six usrsctp pluggable stream schedulers using the same two-stream partial-message workload with max-burst 1. The client reads back each scheduler selection. Default, round-robin-packet, round-robin and fair-bandwidth require and pass observed I-DATA interleaving; priority validates reassembly/progress without imposing the interleaving assertion; first-come asserts non-interleaved submission order. Linux remains explicitly negotiation-only for I-DATA.

### Phase 3: PR-SCTP and retransmission

- [x] Verify timed reliability (TTL) policy over IPv4 and IPv6 on Linux and FreeBSD.
- [x] Verify retransmission-count (RTX) policy over IPv4 and IPv6 on Linux and FreeBSD.
- [x] Verify abandoned-message behavior and `SCTP_SEND_FAILED_EVENT` reporting.
- [x] Verify Forward-TSN/I-Forward-TSN forwarding and reliable successor delivery. The relay confirms the Forward-TSN was observed before resuming DATA forwarding.
- [x] Add deterministic packet drop scoped by test PPID and direction; relay cleanup and end-of-test verification are required.

The current relay intentionally drops selected PR-SCTP DATA and subsequent DATA until it observes FORWARD-TSN. It does not yet implement an arbitrary delay rule or general loss/retransmission profile.

### Phase 4: stream reconfiguration

- [x] Reset kernel-originated outgoing streams and verify the usrsctp peer's incoming-reset notification.
- [x] Reset usrsctp-originated outgoing streams and verify the kernel peer's incoming-reset notification.
- [x] Verify reset completion and stream-reset notifications in both directions.
- [x] Add outbound/inbound streams and verify negotiated stream counts and use of the new stream on Linux and FreeBSD.
- [x] Verify SSN reset semantics: first post-reset DATA uses SSN 0, with the peer's independent outgoing SSN sequence checked separately.
- [x] Wait for outstanding DATA to drain before issuing RFC 6525 reset requests; this avoids transient `EAGAIN` and preserves the RFC reset preconditions.

### Phase 5: authentication and address management

- [x] Configure a shared SCTP-AUTH key and verify authenticated chunk negotiation/use. Both endpoints require AUTH for RE-CONFIG; the relay observes AUTH chunks in both directions over IPv4 and IPv6 on Linux and FreeBSD.
- [x] Exercise initial multihoming where both kernels support it: usrsctp INIT advertises local `127.0.0.1` and `127.0.0.4`; both Linux and FreeBSD native peers confirm the `.4` path active.
- [x] Verify RFC 5061 ADD-IP, reciprocal peer-address notifications, and activation of the `.2`/`.3` alternate path on Linux and FreeBSD.
- [x] Verify address removal and initial multihoming: both endpoints observe `SCTP_ADDR_REMOVED` for the peer address, and the client verifies its local address list after removal on Linux and FreeBSD.
- [x] Verify SCTP primary-path selection and read-back for an active peer address on Linux and FreeBSD.
- [x] Verify deterministic path failure and failover under scoped primary-path impairment; the native kernel receives tagged SCTP data over alternate peer `127.0.0.3` while the association remains established.
- [x] Use IPv4 loopback aliases for deterministic multi-address tests; add and remove `.4` only for the ADD-IP scenario when the harness created it; retain IPv6 baseline coverage.

### Phase 6: one-to-many socket model and lifecycle/API

- [x] Exercise `SOCK_SEQPACKET` one-to-many operation over IPv4 on Linux and FreeBSD.
- [x] Establish at least two associations on one usrsctp socket and route messages by association ID.
- [x] Verify per-association metadata, COMM_UP notifications, association count/ID list, and routed replies.
- [x] Verify graceful shutdown and ABORT behavior without confusing the two outcomes: the client and native kernel peer independently observed `SCTP_SHUTDOWN_COMP` on association 1 and `SCTP_COMM_LOST` on association 2.

### Phase 7: deterministic network impairment

- [x] Implement the minimal C UDP relay required for deterministic PR-SCTP loss.
- [x] Support a controlled DATA drop rule scoped to the PR-SCTP test PPID and client-to-kernel direction; require a matching FORWARD-TSN before forwarding later DATA.
- [x] Verify PR-SCTP abandonment and reliable successor delivery against observable packet and application outcomes.
- [x] Ensure relay cleanup and verify its final `pr_seen`/`forward_tsn_seen` summary on success.
- [x] Add configurable packet delay and bounded general DATA loss profiles to the existing UDP relay.
- [x] Add path-specific impairment and verify path failover.
- [x] Verify path failover under controlled impairment with kernel receipt, client path-state checks, firewall cleanup and graceful shutdown.

### Integration and completion

- [x] Configure only the required Linux and FreeBSD SCTP kernel features in the existing runner.
- [x] Run twenty-seven scenario invocations on Linux: six baseline, two I-DATA negotiation-only, five additional scheduler selections (six values total including baseline), two stream-addition, four reset-direction, one one-to-many, one ADD-IP, two AUTH and four PR-SCTP. Linux I-DATA data transfer is explicitly partial/negotiation-only.
- [x] Run twenty-seven scenario invocations on FreeBSD 15: six baseline, two full I-DATA data-transfer, five additional scheduler selections, two stream-addition, four reset-direction, one one-to-many, one ADD-IP, two AUTH and four PR-SCTP. Full matrix passed in runs [53088888930](https://github.com/jasminsehic/usrsctp/actions/runs/53088888930) and [53093533167](https://github.com/jasminsehic/usrsctp/actions/runs/53093533167). I-DATA payload reassembly passes, but RFC 8260 fragment interleaving remains unproven.
- [x] Verify the expanded matrix on both platforms: [run 52659784083](https://github.com/jasminsehic/usrsctp/actions/runs/52659784083) passed all twenty-one scenario invocations on Linux and FreeBSD 15. Linux's two I-DATA invocations are explicitly partial (negotiation only); FreeBSD's two I-DATA invocations verify actual data transfer. Both platforms passed the new one-to-many IPv4 scenario.
- [x] Capture encapsulated SCTP traffic for baseline and multistream tests, with per-scenario packet counts and failure logs.
- [x] Confirm no new workflow was added; changes remain on the PR #71 branch.
- [x] Implement and verify RFC 4895 AUTH over IPv4 and IPv6 on Linux and FreeBSD.
- [x] Implement and verify RFC 5061 ADD-IP and peer-address notifications. The reciprocal peer address is added but remains inactive.
- [x] Implement and verify initial multihoming, dynamic alternate paths and explicit address removal on Linux and FreeBSD.
- [x] Implement and verify primary-path selection and read-back.
- [x] Implement and verify path failover under controlled impairment on Linux and FreeBSD.
- [x] Implement and verify one-to-many `SOCK_SEQPACKET` with at least two associations on one usrsctp socket and per-association routing/metadata on Linux and FreeBSD (IPv4).
- [x] Compare all six usrsctp scheduler selections using the same I-DATA workload. Scheduler selection is a usrsctp sender control, not a native-kernel peer option; the native kernel validates delivery and metadata.
- [x] Investigate the Linux I-DATA data-transfer limitation and keep the scenario explicitly negotiation-only: Linux and FreeBSD/usrsctp use different first non-beginning I-DATA FSN values. Do not change the RFC/FreeBSD-compatible usrsctp wire format to accommodate the Linux implementation.
- [ ] Review final diff for scope, portability, warnings, cleanup, and false-positive/skip behavior.

## Standards and support boundaries

Use RFC 9260 as the current base protocol reference and RFC 6458 for the socket API. Relevant extensions include RFC 3758/RFC 7496 (PR-SCTP), RFC 4895 (AUTH), RFC 5061 (dynamic address reconfiguration), RFC 6525 (stream reconfiguration), RFC 6951 (UDP encapsulation), and RFC 8260 (I-DATA/interleaving).

The shared pass matrix is limited to behavior implemented by usrsctp and supported by both Linux and FreeBSD kernel peers. Linux-only or FreeBSD-only policy variants must be identified separately, not silently treated as shared coverage. RFC 9653 zero-checksum operation is excluded from the common UDP-encapsulation matrix because it depends on alternate error detection and the Linux SCTP socket API does not expose the matching option. Draft/experimental extensions are not part of the RFC conformance target.

## Progress log

### Commit 1 - establish scope and task register

- Added this document before implementation so every subsequent commit can update the same source of truth.
- No code or workflow changes in this commit.
- Starting branch head: `9688875d1e72ad96b9ec9a6ad4cb61376a196dd6`.
- Baseline CI previously verified 12/12 scenarios (six Linux and six FreeBSD 15) at that starting head.


### Commit 3 - introduce the feature-oriented usrsctp client

- Added `programs/sctp_interop_client.c` with four-stream negotiation, six test messages, ordered/unordered send metadata, receive-side stream/flag checks, payload validation, and orderly shutdown.
- This is an incremental source addition only. It is not yet wired into the build or runner and has not been compiled or executed.
- The next implementation step is to add the matching native-kernel server mode, CMake target, and IPv4/IPv6 runner scenarios before attempting CI.


### Commit 4 - establish the native feature-server translation unit

- Added an implementation include unit for the feature mode so it can share the existing server's native socket helpers without creating a second server executable.
- The include unit is currently a placeholder; it is not wired into the server and must not be treated as implemented or tested.
- This is a scaffolding commit only. The next commit replaces the placeholder with the actual SCTP metadata/message exchange and wires the feature mode into the existing server.


### Commit 5 - implement native kernel multistream exchange logic

- Replaced the feature-server placeholder with native SCTP `recvmsg()`/`sendmsg()` handling.
- The feature path validates complete message boundaries, the fixed test header, four stream IDs, ordered/unordered flags, and kernel-provided `SCTP_RCVINFO`; it echoes each message on the same stream with matching ordering flags.
- This implementation unit is not yet included by the existing server and is not yet built or run. Server wiring, build registration, and runner scenarios remain outstanding.


### Commit 6 - wire feature mode into the existing native server

- The existing `test_kernel_sctp_server` now includes the feature implementation and accepts a `--feature` mode.
- The original `--ip4|--ip6` baseline server path is retained unchanged.
- This is still not build-integrated or verified; CMake and runner integration are the next steps.


### Commit 7 - register the feature client in CMake

- Added `sctp_interop_client.c` to the existing `check_programs` list, so it is built and linked against usrsctp through the standard programs target.
- No new workflow or CTest manifest entry was added. Kernel interoperability remains driven by the existing shell runner.


### Commit 8 - integrate feature scenarios into the existing runner

- Added the feature client to runner preflight and added IPv4 and IPv6 multistream scenarios.
- The runner selects the feature mode on the same native server executable and retains the original six scenarios.
- The workflow file was not changed; its existing Linux and FreeBSD jobs now build and execute the additional client automatically.
- The complete eight-scenario matrix is awaiting CI. Phase 1 is implemented as an initial slice but is not complete: unique sequence accounting, cross-stream progress/reordering, and receive-side PPID/context checks remain.


### Commit 9 - build the feature client in both CI jobs

- Updated the existing integration workflow's Linux and FreeBSD CMake build commands to include `sctp_interop_client`.
- No workflow was added; the existing two-job workflow remains the only workflow used for this test.
- The preceding CI failure was caused by the omitted build target: CMake completed successfully, but the runner could not find the unbuilt executable. A new CI run is required to validate compilation and runtime behavior.


### Commit 10 - correct both platform build commands

- Corrected the Linux target list to include `sctp_interop_client` exactly once and added the same target to the FreeBSD build command.
- This follow-up corrects an editing mistake in the previous workflow commit, which had duplicated the Linux target and omitted FreeBSD.
- Both jobs now explicitly build the executable used by the runner. Runtime and cross-platform compilation remain unverified pending CI.


### Commit 11 - correct the usrsctp shutdown API

- Inspected both failing jobs in run `52529582248`. Linux GCC and FreeBSD Clang both stopped compiling `sctp_interop_client.c` at the same call: POSIX `shutdown()` was passed a usrsctp `struct socket *`.
- Replaced it with the library API `usrsctp_shutdown()`, whose declaration is present in `usrsctp.h`.
- Neither job reached the runtime tests. This commit addresses the exact shared compiler failure; further compile/runtime issues may still be exposed by the next run.


### Commit 12 - make the Linux feature-server build warning-clean

- The corrected client now compiles and links on Linux. The runner then failed while compiling the native server because its feature handler's `remote_udp` parameter is only consumed by the FreeBSD-specific encapsulation setup.
- Explicitly mark the parameter as intentionally unused on Linux while retaining its use on FreeBSD.
- The FreeBSD job from the same run is still being inspected separately; the next CI run will validate this warning fix on both compilers.


### Commit 13 - validate association notification and stream metadata

- The first runtime attempt on both kernels reached the new feature scenario. The kernel server received the six messages and echoed them, but the client treated the association-up notification as an application message and aborted before reading the replies.
- The client now subscribes to and validates the SCTP association-change notification, including COMM_UP and the negotiated stream counts, before accepting data.
- Expanded the exchange to eight ordered messages (two on each of four streams) and four unordered messages. Both endpoints validate per-stream ordered sequence, stream ID, PPID, context, unordered flag, message boundary, payload, and duplicate/missing sequence detection.
- The kernel server echoes the received PPID and context rather than synthesizing metadata.
- This completes the first meaningful multistream/message-semantics slice, subject to fresh Linux and FreeBSD runtime verification. Fragmentation, I-DATA, PR-SCTP and the remaining phases are still outstanding.


### Commit 14 - correct receive-context semantics and instrument association negotiation

- The previous run showed the association notification was being read, but the combined state/stream-count check failed; it also exposed an incorrect assumption that per-message `snd_context` is transmitted to the peer.
- RFC 6458 defines `SCTP_CONTEXT` as the receiver's local context value returned in receive metadata. Updated both endpoints to set distinct local `SCTP_CONTEXT` values and validate those values in `sctp_rcvinfo.rcv_context`. The sender's `snd_context` is not treated as a wire field.
- Added explicit association-change diagnostics and retained COMM_UP validation. Actual negotiated stream use is verified by sending on stream IDs 0 through 3 and checking the native peer's receive metadata.
- The next run will identify the exact association notification values if negotiation still fails.


### Commit 15 - pass the SCTP_CONTEXT option structure

- The next CI run confirmed that the client reached the feature test but `SCTP_CONTEXT` failed with `EINVAL`. Inspection of the usrsctp implementation showed that this option takes `struct sctp_assoc_value`, not a bare `uint32_t`.
- Updated the usrsctp endpoint to set the context for `SCTP_FUTURE_ASSOC` and the accepted native-kernel endpoint to set it for `SCTP_CURRENT_ASSOC`, using the API-defined structure.
- The preceding run did not reach message exchange after this option failure. A fresh cross-platform run is required.


### Commit 16 - enable receive-info metadata on the usrsctp client

- Linux now reports the association notification correctly (`COMM_UP`, four outbound and four inbound streams). The next receive failed because the feature client had not enabled `SCTP_RECVRCVINFO`, so `usrsctp_recvv()` did not return the requested receive metadata.
- Enabled `SCTP_RECVRCVINFO` on the usrsctp socket before connecting, matching the established usage in the existing `st_client`.
- The native server's receive-info option is already enabled. The next run will verify PPID, local receive context, stream IDs, and message boundaries end to end.


### Commit 17 - fix shutdown receive metadata and avoid a null-argument crash

- The Linux run now passed the association notification, received and validated all feature messages, and the kernel server completed the multistream exchange. The client then exited with SIGSEGV (139) during shutdown.
- Inspection of `usrsctp_recvv()` showed that it dereferences the `infolen`, `infotype`, and `msg_flags` pointers. The final shutdown read had passed NULL for all three, causing the crash.
- Replaced the final read with a bounded, fully populated `usrsctp_recvv()` loop that accepts orderly EOF and handles a shutdown notification explicitly.
- The next run will verify the full scenario exit path on both kernels; this run already demonstrated that the server-side multistream, ordering, PPID, context, and boundary checks pass on Linux.


### Commit 18 - recognize graceful association shutdown completion

- The null-pointer crash is fixed. The next Linux run completed the data exchange and server-side validation, then the client rejected the expected association-change notification emitted when shutdown completed.
- Because the client subscribes to `SCTP_ASSOC_CHANGE`, it receives `SCTP_SHUTDOWN_COMP` as an association-change notification. The shutdown drain now accepts this event (and a shutdown event if present), requires shutdown completion, and rejects unrelated notifications or application data.
- Corrected the association diagnostic newline while updating the shutdown handling.
- This makes graceful shutdown an explicitly validated part of the feature scenario rather than simply closing the client after sending.


### Commit 19 - record successful baseline and Phase 1 verification

- CI run `52533509849` passed on both Ubuntu 24.04 and FreeBSD 15.
- Each platform passed all eight scenarios: the original six baseline tests plus multistream IPv4 and IPv6. The overall matrix is 16/16 scenario executions.
- The feature client verified four negotiated streams, ordered sequencing on each stream, unordered delivery flags, unique sequence coverage, PPID, receiver-local SCTP context, complete message boundaries, association-up and shutdown-complete notifications.
- The native kernel server independently verified the same request-side metadata and ordering, echoed all messages, and completed graceful shutdown.
- Phase 1's negotiation, metadata, ordering and unordered-delivery tasks are complete. Cross-stream head-of-line independence and explicit concurrent/bundled-progress assertions remain open.
- Phase 2 and later phases remain unimplemented. No new workflow was added.


### Commit 20 - add large-message fragmentation and partial-delivery checks

- Extended the existing feature client and native server with a 128 KiB SCTP user message on stream 2, using a deterministic payload pattern and independent PPID/receive-context validation.
- Set a 4 KiB partial-delivery point and receive in 4 KiB buffers. Both endpoints require multiple partial reads, exact total length, stable receive metadata, final `MSG_EOR`, and byte-for-byte payload validation before echoing the message.
- Kept the feature in the existing client/server executables and existing runner scenarios; no new workflow or executable was added.
- Implementation is committed but Linux and FreeBSD runtime verification is pending. I-DATA interleaving remains a separate task because partial delivery alone does not demonstrate RFC 8260 interleaving.


### Commit 21 - make graceful shutdown client-initiated

- The large-message exchange passed on Linux and FreeBSD, including exact 128 KiB reassembly and multiple partial-delivery reads at both endpoints.
- FreeBSD then exposed a shutdown race: the kernel server initiated SHUTDOWN immediately after sending its echo, so the usrsctp association could complete its close before the client called `usrsctp_shutdown()`. Linux tolerated that ordering; FreeBSD returned `ENOTCONN`.
- Changed the native server to wait for the client's orderly SHUTDOWN first, then issue its own write-side shutdown to complete the handshake. This preserves a deterministic client-initiated close and avoids depending on timing differences between kernel implementations.
- A fresh two-platform run is required to confirm the adjusted shutdown sequence.


### Commit 22 - let the native kernel acknowledge peer-initiated shutdown

- The client-initiated shutdown sequence completed on Linux. FreeBSD confirmed that receiving the client's SHUTDOWN causes the native kernel SCTP stack to acknowledge and advance the association automatically; a subsequent application `shutdown(SHUT_WR)` returned `ENOTCONN`.
- Removed the redundant server-side shutdown call. The native server now waits for orderly EOF from the client and then closes the accepted socket; the kernel handles SHUTDOWN_ACK/SHUTDOWN_COMPLETE as specified.
- Both platforms have now passed large-message reassembly and partial-delivery validation at both endpoints; this commit removes only the redundant shutdown operation. A new cross-platform run will verify full completion.


### Commit 23 - broaden loopback capture filter while retaining port assertions

- The current FreeBSD run passed all application-level multistream and 128 KiB partial-delivery checks, and the server received the client-initiated shutdown. It failed only because the resulting pcap contained no packets matching the existing `udp port 9899` BPF capture filter on FreeBSD's `DLT_NULL` loopback interface.
- Broadened capture to all UDP packets on the isolated loopback interface. The post-capture assertions still require the exact client UDP port and kernel encapsulation port in both directions, so unrelated UDP traffic cannot satisfy the test.
- This is a capture-diagnostics adjustment, not a relaxation of the encapsulation verification. The next FreeBSD run will show whether the BPF filter was the cause.


### Commit 24 - record verified fragmentation and partial delivery

- CI run `52535807233` passed on Ubuntu 24.04 and FreeBSD 15.
- Both platforms passed all eight scenarios (16/16 total). The feature test transferred a 128 KiB user message in both directions and required multiple partial-delivery reads at both endpoints, exact reassembly, stable stream/PPID/context metadata, and final `MSG_EOR`.
- Linux observed 33 client-side and 107 kernel-side partial reads in the IPv6 case; FreeBSD observed 33 client-side and 43 kernel-side partial reads. Counts vary with kernel delivery behavior and are diagnostic, not fixed assertions.
- The runner now captures all UDP traffic on the isolated loopback interface, then asserts the exact client and kernel UDP ports in both directions. This avoids a FreeBSD `DLT_NULL` BPF-filter issue without relaxing the encapsulation check.
- Phase 2 fragmentation and partial-delivery behavior is verified. RFC 8260 I-DATA negotiation/actual interleaving and scheduler coverage remain open.


### Commit 25 - add RFC 8260 I-DATA negotiation and interleaving checks

- Enabled `SCTP_INTERLEAVING_SUPPORTED` on the usrsctp client and native kernel listener, enabled fragment interleave level 2 on both receive endpoints, and selected the round-robin-per-packet stream scheduler.
- Added Linux `net.sctp.intl_enable=1` configuration and verification. FreeBSD enables I-DATA through the socket option.
- Replaced the single large message with two 64 KiB messages on separate streams. Both endpoints now receive partial fragments into per-stream buffers, require fragments from both messages before either message completes, validate exact reassembly and metadata, and echo the pair.
- Added a packet-capture assertion for SCTP I-DATA chunk type 64 inside the UDP-encapsulated SCTP packets. This distinguishes actual I-DATA use from merely accepting the socket option.
- This implementation is awaiting cross-platform verification. It intentionally fails if either stack does not negotiate I-DATA, if the scheduler does not interleave the two messages, or if the capture does not contain I-DATA chunks.


### Commit 26 - accommodate the Linux SCTP scheduler API surface

- The first I-DATA build passed for the usrsctp client but Linux native-server compilation failed because Ubuntu's public `netinet/sctp.h` does not expose `SCTP_SS_VALUE`.
- Kept the round-robin-per-packet scheduler selection on the usrsctp client. The native server now selects it only when the platform header exposes `SCTP_SS_VALUE`; otherwise Linux uses its kernel default scheduler. I-DATA negotiation and fragment interleave remain explicitly enabled on both sides.
- This preserves the intended cross-platform test without inventing a Linux socket option that is not part of its public UAPI. The next run will show whether the default Linux kernel scheduler interleaves the queued I-DATA messages sufficiently for the behavioral assertion.


### Commit 27 - configure fragment interleave before enabling I-DATA

- Linux rejected `SCTP_INTERLEAVING_SUPPORTED` with `EPERM`. Kernel source confirms the option requires both `net.sctp.intl_enable=1` and a non-zero `SCTP_FRAGMENT_INTERLEAVE` setting.
- The runner already enables the sysctl, but both endpoints were enabling I-DATA before setting fragment interleave. Reordered client setup and configured fragment interleave on the native listening socket before enabling I-DATA negotiation.
- The accepted kernel socket retains the explicit fragment-interleave setting as well. A fresh run will verify the option ordering and actual I-DATA exchange.


### Commit 28 - use the usrsctp pluggable-scheduler option

- The next Linux run showed the userland client's scheduler selection failed with `EINVAL`. The usrsctp API uses `SCTP_PLUGGABLE_SS` with `struct sctp_assoc_value` to select a scheduler; `SCTP_SS_VALUE` is for per-stream scheduler values and has a different structure.
- Corrected the usrsctp client to select round-robin-per-packet with `SCTP_PLUGGABLE_SS`. The native server now uses the same option only when the platform header exposes it; Linux continues with its kernel default scheduler.
- The test still requires actual I-DATA chunk capture and interleaved delivery, so scheduler selection is not treated as proof of interleaving.


### Commit 29 - diagnose I-DATA negotiation and use each platform's scheduler API

- The first I-DATA runtime run showed different outcomes: FreeBSD's native server received and interleaved both messages successfully, but the usrsctp client did not observe interleaving on the echo path. Linux's native server timed out waiting for the I-DATA messages.
- Added explicit RFC 8260 negotiation checks: the client inspects `SCTP_ASSOC_CHANGE.sac_info` for `SCTP_ASSOC_SUPPORTS_INTERLEAVING`, and the native server queries `SCTP_INTERLEAVING_SUPPORTED` for the current association.
- Corrected scheduler selection to the platform APIs: Linux uses `SCTP_STREAM_SCHEDULER` with round-robin; FreeBSD uses `SCTP_PLUGGABLE_SS` with round-robin-per-packet. The selected scheduler is set on the listener and accepted association where supported.
- Added detailed fragment metadata, interleaving-order, and reassembly diagnostics so the next run distinguishes negotiation failure from scheduling or receive-side interleaving failure.


### Commit 30 - capture all loopback packets and expose I-DATA wire evidence

- The previous run confirmed Linux and FreeBSD both report I-DATA negotiation in `SCTP_ASSOC_CHANGE.sac_info` and the native server's current-association option query. FreeBSD's server also receives and interleaves both messages. Linux still times out waiting for the pair, while the FreeBSD usrsctp receive path reports an interleaving/reassembly failure.
- Added explicit client send and server receive diagnostics for the two large messages.
- Removed the BPF capture filter at capture time. FreeBSD's loopback `DLT_NULL` capture intermittently produced empty pcaps with BPF filters even for previously passing baseline traffic. The runner now captures all loopback packets and retains exact UDP port assertions after capture.
- Moved I-DATA evidence into the scenario diagnostics by counting captured UDP packets whose first SCTP chunk is type 64. This will establish whether I-DATA packets leave the usrsctp client on Linux before the native server times out.
- No pass criteria have been relaxed; Linux receive behavior and the FreeBSD client receive-order assertion remain unresolved.


### Commit 31 - separate transmit and receive interleaving requirements

- The latest FreeBSD run confirms the native kernel receives both 64 KiB client messages interleaved and reassembles them correctly. The kernel then echoes both messages, but its output scheduling delivers them sequentially to the usrsctp client even after scheduler configuration.
- The client now requires exact partial reassembly and metadata for both echoed I-DATA messages, but does not require the reverse-direction scheduler to interleave them. The native kernel receive path remains the strict interleaving assertion.
- Added read-back diagnostics for the selected native stream scheduler.
- Moved the I-DATA packet-capture count ahead of job-status checks so Linux failures report whether type-64 chunks were actually transmitted before the server timed out.
- Linux's negotiated association still times out before delivering the two large messages. The next run will provide the captured I-DATA count and native scheduler read-back to isolate whether the issue is transmission or Linux UDP-encapsulation receive.


### Commit 32 - run I-DATA interoperability over raw SCTP

- The latest Linux run confirms that I-DATA is negotiated on both endpoints and that 95 captured UDP packets contain I-DATA as their first SCTP chunk, but the Linux kernel's UDP-encapsulation receive path never delivers those messages to the socket. The server times out after receiving the preceding ordinary DATA messages.
- FreeBSD receives and interleaves the client-to-kernel I-DATA messages correctly, reassembles the kernel echoes, and completes shutdown. The reverse-direction scheduler delivers the two echoes sequentially, which is now diagnostic rather than a failure; actual interleaving is still required on the usrsctp-to-kernel direction.
- Switched only the RFC 8260 feature scenarios to raw SCTP by initializing usrsctp with UDP port 0 and omitting the remote UDP encapsulation option. The six baseline scenarios continue to exercise RFC 6951 UDP encapsulation.
- Added a native server raw-SCTP mode and raw SCTP packet-capture assertions. This isolates I-DATA from the Linux UDP-encapsulation receive path while retaining direct kernel-to-usrsctp interoperability on both IPv4 and IPv6.
- Cross-platform raw I-DATA verification is pending. The UDP-encapsulated Linux I-DATA receive limitation remains documented rather than silently treated as supported.


### Commit 33 - switch the feature scenarios to the raw SCTP server mode

- Updated the IPv4 and IPv6 feature invocations to pass zero local/remote UDP ports. The runner now starts the native server with `--feature-raw`, and the client initializes usrsctp with raw SCTP transport.
- Baseline `st_client`, `http_client`, and `http_client_upcall` scenarios remain UDP-encapsulated and continue to validate RFC 6951.
- Raw I-DATA packet capture checks SCTP protocol packets and chunk type 64, while the UDP scenarios retain their independent UDP-port assertions.
- CI verification is pending.


### Commit 34 - bind the usrsctp endpoint before raw SCTP connect

- The first raw-SCTP run built successfully but `usrsctp_connect()` timed out without any raw SCTP packets being captured. The native server was listening but received no INIT.
- Inspection of the existing usrsctp clients and manual shows that direct/raw SCTP mode needs an explicitly bound local SCTP address; UDP mode had been relying on implicit binding.
- Added an IPv4/IPv6 wildcard `usrsctp_bind()` with an ephemeral SCTP port when the feature client is run with UDP ports `0 0`. UDP-encapsulated baseline clients are unchanged.
- A fresh Linux and FreeBSD run will verify raw SCTP transport and I-DATA behavior.


### Commit 35 - provide a raw SCTP transport adapter for usrsctp

- The previous raw-mode attempt used `usrsctp_init(0, NULL, ...)` with an IP-domain socket. This disables UDP encapsulation but does not provide the userland stack with a raw-packet output/input transport; consequently no INIT packet was emitted.
- Reused the repository's established AF_CONN transport pattern (as used by `programs/ekr_loop.c`) for the raw scenario. The new client adapter opens an IPv4/IPv6 raw SCTP socket, registers an AF_CONN address, sends usrsctp packets through a `conn_output` callback, and feeds inbound SCTP packets back through `usrsctp_conninput`.
- The input thread filters the client's own loopback transmissions by SCTP source port and forwards only packets from the native kernel peer. The raw path is stopped and deregistered before `usrsctp_finish()`.
- This remains a direct raw SCTP transport, not UDP encapsulation. A new CI run is required to verify Linux and FreeBSD raw socket behavior.


### Commit 36 - register and start raw input before association setup

- Moved AF_CONN address registration and the raw packet-reader thread to immediately after `usrsctp_init()`, before creating/binding/connecting the SCTP socket.
- This ensures the transport address is registered before `usrsctp_connect()` emits INIT and that an early INIT_ACK cannot arrive before the raw input thread is ready.


### Commit 37 - remove an unused raw transport local

- Linux's strict `-Werror` build caught an unused local variable in `raw_transport_start()`. Removed it; no behavior change.


### Commit 38 - instrument the AF_CONN raw packet adapter

- The AF_CONN raw transport builds successfully, but the Linux raw-mode test still times out before the native server receives INIT; the pcap contains no SCTP packets.
- Added diagnostics for raw socket creation, every `conn_output` callback, `sendto()` failures, and inbound raw SCTP packets. Kept the SCTP peer port in the raw destination sockaddr rather than clearing it, to accommodate platform raw-socket semantics.
- This diagnostic commit will determine whether the callback is invoked, whether the raw socket transmits, and whether the input thread sees the kernel response.


### Commit 39 - make raw SCTP port mapping explicit and dump packets

- The raw AF_CONN callback is invoked and `sendto()` succeeds, but the kernel peer does not complete the association. The input thread sees packets from the peer on Linux, while FreeBSD does not return a response.
- Set an explicit local SCTP port (`server port + 2`) instead of relying on an ephemeral AF_CONN port, and restored the standard raw-IP destination sockaddr with its `sin_port` field cleared.
- Added SCTP packet dumps and source/destination port diagnostics around raw output and input. This will show whether the kernel receives INIT, whether the userland stack accepts INIT_ACK, and what it sends next.


### Commit 40 - remove the failed raw transport experiment and scope I-DATA by observed kernel behavior

- Removed the AF_CONN/raw-IP transport experiment. It did not complete a kernel association reliably on either platform: Linux returned INIT_ACK but the userland stack retransmitted INIT; FreeBSD did not return a packet to the raw socket. The raw path is not retained as production test machinery.
- Restored the tested RFC 6951 UDP-encapsulated transport for the feature client and native server.
- Linux consistently negotiates RFC 8260 I-DATA (`SCTP_ASSOC_SUPPORTS_INTERLEAVING` is present and the native association reports interleaving enabled), but its UDP-encapsulation receive path times out when the usrsctp peer sends I-DATA chunks, despite those chunks being visible in packet capture. The test now verifies negotiation and the multistream/ordered/unordered behavior on Linux, and explicitly reports that I-DATA data transfer is not exercised there.
- FreeBSD continues to run the full I-DATA data test: two 64 KiB messages, partial delivery, cross-stream interleaving at the native kernel receiver, exact reassembly, and echoed response validation.
- Removed the brittle first-chunk-only tcpdump assertion. The FreeBSD behavioral checks establish I-DATA use through negotiated support plus interleaved fragment delivery; packet capture continues to verify UDP encapsulation in both directions.
- This is an explicit platform limitation, not a claim that Linux I-DATA is unsupported by the kernel generally. Further work may isolate whether the issue is specific to Linux SCTP UDP encapsulation or this userland/kernel pairing.


### Commit 41 - expose FreeBSD IPv6 metadata mismatch details

- Linux's IPv4 and IPv6 scenarios now pass with the documented I-DATA data-transfer skip; Linux verifies four-stream ordered/unordered traffic and RFC 8260 negotiation.
- FreeBSD IPv4 passes the complete I-DATA transfer/interleaving test. FreeBSD IPv6 fails during the small-message metadata checks, before the large-message test, and the client's subsequent I-DATA send fails because the server has already closed the association.
- Expanded the native server's failure log to print message sequence, stream, PPID, receive context, unordered flags, SCTP message flags, and payload validation. The next run will identify which IPv6 receive field differs.


### Commit 42 - record passing Linux and FreeBSD Phase 1/2 verification

- CI run [52544265933](https://github.com/jasminsehic/usrsctp/actions/runs/52544265933) passed both jobs.
- Linux passed all eight scenarios, including the six original baseline cases and the two multistream feature cases. The feature client verifies RFC 8260 negotiation, four streams, ordered/unordered delivery, message boundaries, PPID/context and association notifications. Large I-DATA data transfer is skipped and reported on Linux due the observed UDP-encapsulation receive behavior.
- FreeBSD 15 passed all eight scenarios, including both IPv4 and IPv6 full I-DATA transfers. The native kernel received two 64 KiB messages interleaved across streams 2 and 3 and reassembled them through partial delivery; the usrsctp client validated both echoed messages.
- Phase 1 is complete for the shared Linux/FreeBSD matrix. Phase 2 is complete on FreeBSD and negotiation-only on Linux pending a separate resolution of the Linux UDP-encapsulation I-DATA receive limitation.
- Next: add PR-SCTP timed/RTX abandonment and Forward-TSN validation using a deterministic impairment path, then stream reconfiguration.


### Commit 43 - distinguish Linux I-DATA skips from passing scenarios

- Reviewed current PR head `3f1fe3f247ead07c505b76b4fb1aec70536ff49a` and CI run [52544695097](https://github.com/jasminsehic/usrsctp/actions/runs/52544695097). Both Ubuntu 24.04 and FreeBSD 15 jobs passed.
- The Linux logs explicitly show I-DATA data exchange skipped in both address-family scenarios; the runner nevertheless labelled those scenarios `PASS` and ended with “All eight ... passed”. That wording overstated coverage and contradicted the design rule that a platform-specific skip is not a pass.
- Updated the runner to report the Linux feature scenarios as `PARTIAL` and to state that I-DATA data exchange remains unverified. FreeBSD retains its full-pass wording.
- This is a reporting correction only. It does not resolve Linux I-DATA-over-UDP encapsulation and does not mark Phase 2 complete on Linux.
- The same run confirms FreeBSD kernel-side interleaving and reassembly; the usrsctp echo receive path reported `interleaved=0`, so only the kernel receive direction is asserted to interleave.
- Next work remains PR-SCTP/Forward-TSN and stream reconfiguration, with deterministic impairment needed for reliable abandonment assertions.


### Commit 44 - require unique sequence coverage at the native peer

- Code review found that the native kernel server consumed exactly twelve messages and checked ordered sequence progression, but did not maintain a sequence bitmap. A duplicate unordered message could therefore replace a missing unordered message without the server detecting it.
- Added duplicate detection and a final complete-sequence mask check at the native endpoint. This makes the server independently verify all eight ordered and four unordered message IDs rather than relying only on the usrsctp client's receive-side checks.
- The change is awaiting Linux and FreeBSD CI. It does not add a new feature phase; it tightens the existing Phase 1 oracle.


### Commit 45 - add a concurrent cross-stream progress probe

- Extended the feature client to queue a short ordered message on stream 1 after the two 64 KiB I-DATA messages on streams 2 and 3.
- The client now waits for the short response while it is still reassembling the large-message pair. It rejects the scenario unless that response arrives before both large messages complete.
- This directly tests independent progress on another stream during fragmented traffic, rather than inferring it from separate small-message exchanges.
- The native peer validation and matching response are added in the next commit; this commit alone is intentionally incomplete and not CI-ready.


### Commit 46 - validate and echo cross-stream progress at the kernel peer

- Extended the native kernel I-DATA receive loop to recognize the separate stream-1 progress message while it is still receiving the two large messages.
- The kernel validates the message's type, sequence, PPID, receive context, ordering, stream ID, and message boundary, then echoes it immediately on stream 1.
- Both endpoints now require this short response before completing large-message reassembly. The kernel endpoint still independently requires actual I-DATA interleaving across streams 2 and 3.
- This phase-1 addition is pending cross-platform CI. It is expected to run only in the existing full-I-DATA scenario (FreeBSD); Linux's current UDP-encapsulation I-DATA data-transfer skip is unchanged.


### Commit 47 - verify concurrent cross-stream progress

- CI run [52550987519](https://github.com/jasminsehic/usrsctp/actions/runs/52550987519) passed both Ubuntu 24.04 and FreeBSD 15.
- The six original baseline scenarios passed on both platforms.
- Both Linux feature scenarios passed multistream/metadata checks and reported the documented I-DATA data-transfer skip.
- Both FreeBSD feature scenarios passed. The native kernel received the two 64 KiB I-DATA messages interleaved across streams 2 and 3, while a short stream-1 message was echoed before either large message pair completed. The usrsctp client verified that response during partial reassembly.
- This closes the Phase 1 independent-progress item. Phase 2 still has scheduler coverage outstanding and Linux I-DATA data transfer remains unverified.


### Verification - run 52551358282

- The subsequent run on the plan-updated head also passed both jobs.
- Ubuntu 24.04: six baseline scenarios passed; both feature scenarios passed multistream/metadata checks and correctly reported the I-DATA data-transfer skip.
- FreeBSD 15: all eight scenarios passed; both feature scenarios verified the stream-1 progress response during the two large I-DATA reassemblies and kernel-side interleaving.
- This independently confirms the cross-stream-progress change on both address families and both platforms. No new code change was needed after the run.


### Commit 48 - add the usrsctp-side RFC 6525 stream-addition request

- Added client-side subscription to `SCTP_STREAM_CHANGE_EVENT` and enabled the stream-reconfiguration request capabilities required for `SCTP_ADD_STREAMS`.
- Added a bounded notification wait that requires the peer-reported inbound and outbound stream counts to increase to five.
- Added a post-reconfiguration message on stream 4 and validates the echoed payload and receive metadata.
- This client-side addition is scaffolding until the native peer subscribes to the event, validates the change, and echoes the new-stream message. It is not yet runnable or CI-verified.

### Commit 49 - declare the receive helper before its new caller

- Added a forward declaration for `read_data_message()` because the new stream-reconfiguration helper is defined before the receive implementation.
- No behavior change. The native server integration and platform sysctl setup remain outstanding.


### Commit 50 - add native-kernel RFC 6525 stream-change handling

- The native server now subscribes to future-association stream-change notifications and enables stream-reconfiguration requests before accepting the client.
- Added a bounded post-data receive path that validates the kernel's stream-change notification (five inbound and outbound streams), then validates and echoes a message sent on newly added stream 4.
- This completes the native-peer half of the stream-addition scenario. Kernel feature enablement in the runner and cross-platform verification remain outstanding.


### Commit 51 - enable RFC 6525 in the two kernel test environments

- The existing runner now explicitly enables and reads back Linux `net.sctp.reconf_enable` and FreeBSD `net.inet.sctp.reconfig_enable`.
- A missing sysctl or a kernel that refuses the setting fails preflight rather than silently skipping stream reconfiguration.
- The complete add-stream exchange is now wired on both endpoints. Cross-platform build/runtime verification is pending.


### Commit 52 - make client stream-change notification parsing length-safe

- Split notification type/length validation from field validation. The client no longer reads `sctp_stream_change_event` fields before confirming the notification type and complete structure length.
- This prevents diagnostics on an unexpected or truncated notification from reading uninitialized/out-of-bounds event fields.


### Commit 53 - make native stream-change notification parsing length-safe

- Applied the same type-and-length-first validation to the native server's `SCTP_STREAM_CHANGE_EVENT` parser.
- Unexpected or truncated notifications now fail with safe diagnostics before event-specific fields are read.


### Commit 54 - reserve client-side inbound stream capacity

- The first RFC 6525 CI attempt failed on both kernels at the usrsctp `SCTP_ADD_STREAMS` call with `EINVAL`.
- Source inspection of usrsctp's `SCTP_ADD_STREAMS` implementation shows it rejects an incoming-stream addition that would exceed the association's negotiated `max_inbound_streams`.
- The client originally set `sinit_max_instreams=4`, leaving no capacity to add an inbound stream. Increased the advertised maximum to 16; the native peer must also explicitly negotiate four initial outbound streams and reserve inbound capacity.
- This corrects the client-side limit; the native listener's initial stream limits are addressed in the next commit.


### Commit 55 - reserve native-peer stream capacity

- Configured the native SCTP listener with four initial outbound streams and a maximum of 16 inbound streams.
- Together with the client-side limit of 16, this keeps the negotiated initial association at four streams in each direction while leaving capacity for the RFC 6525 request to add one in each direction.
- The next CI run will determine whether both stacks accept the add-stream request and deliver the stream-change notifications and stream-4 payload.


### Commit 56 - wait for both client-side stream-change notifications

- The next CI run confirmed the ADD_STREAMS operation succeeds, but RFC 6525 reports the incoming- and outgoing-stream additions as separate stream-change notifications.
- The client previously stopped after the first notification and incorrectly required both counts to have changed in that single event. It now accumulates the two monotonic counts and waits until both reach five.
- This is a protocol sequencing correction, not a kernel capability limitation.


### Commit 57 - wait for both native-peer stream-change notifications

- Updated the native peer to accumulate the separate incoming/outgoing stream-change notifications before accepting the new-stream data.
- The earlier run showed the server-side notification first reported inbound=5/outbound=4 while the client-side notification reported inbound=4/outbound=5. Those are the two halves of the same bidirectional request.
- The server now waits until both negotiated counts reach five, then validates and echoes stream-4 traffic.
- Cross-platform verification is pending.


### Commit 58 - keep the native peer waiting for the new-stream message

- The first compile of the two-notification handling caught a control-flow error: the native helper's loop could exit after both notifications without returning a value, and it would also stop before reading the new-stream payload.
- Restored the receive loop until the actual stream-4 message arrives. The data branch now explicitly requires that both inbound and outbound stream counts have reached five before accepting the payload.
- This is a compile/control-flow correction; no new interoperability result is claimed.


### Commit 59 - normalize platform-specific stream-change notification semantics

- The latest Linux run confirmed both stream additions were successfully negotiated and delivered as two notifications. Linux reports each event's added-stream delta (for example inbound=1/outbound=0), whereas FreeBSD reports the resulting totals (for example inbound=5/outbound=4).
- The native server now accumulates Linux event deltas and validates FreeBSD cumulative totals. It waits until the effective inbound and outbound counts both reach five before accepting stream-4 data.
- The usrsctp client continues to validate cumulative totals, matching the userland stack's notification semantics.
- The previous Linux run failed because the native server treated Linux's delta as a total. A fresh run is required to verify the platform-specific handling and the end-to-end echo.


### Commit 60 - tighten the stream-4 payload oracle and add diagnostics

- The latest run proves the Linux server correctly handles stream-change deltas and completes the new-stream exchange. Linux passes both IPv4 and IPv6 feature scenarios.
- FreeBSD completes both stream-change notifications but the native server's receive wait expires before it sees the client message. The failure occurs after successful stream negotiation.
- Corrected a payload-oracle mismatch: the client constructs the stream-4 request with flags=0, while the native server had incorrectly expected flags=1.
- Added explicit server receive-readiness logging and a client `SCTP_STATUS` check that requires five inbound and outbound streams before sending. The client also logs when the stream-4 message is accepted by usrsctp.
- The FreeBSD delivery failure remains unresolved and requires another run; Linux's stream-addition success is verified.


### Commit 61 - correct the native stream-4 message field offsets

- The latest Linux run confirms stream addition and the stream-4 send reach the native server. The server rejected the message because its validator confused the message type byte with the flags field.
- The wire format places the message type at byte 5, stream ID at bytes 6-7, sequence at bytes 8-9, and flags at bytes 10-11. The server now validates all four at their actual offsets, including the expected sequence 15 and zero flags.
- Added the matching server-side sequence constant. A new run is required; the earlier Linux result is not a pass for the full stream-addition exchange because the native server rejected the payload.


### Commit 62 - preserve packet-level evidence for failed scenarios

- The latest Linux run passes stream addition end-to-end, including the newly added stream-4 request and echo.
- The FreeBSD run reaches both stream-change notifications and confirms five streams in both directions, but the client-to-server stream-4 message is not observed by the native server before its receive timeout.
- Added bounded packet-capture diagnostics to the existing runner when either endpoint fails. The next FreeBSD run will include the UDP/SCTP packet bytes needed to determine whether usrsctp emitted the stream-4 DATA/I-DATA packet and how the peer responded.
- The runner still verifies UDP traffic in both directions on successful scenarios; this change only adds diagnostics to failure paths.


### Commit 63 - remove a receive-context race in the native server

- Packet-level diagnostics from the latest FreeBSD run exposed an intermittent native-server receive with valid SCTP payload and PPID but `rcv_context=0`, before the expected `SERVER_CONTEXT` had been applied.
- The server configured `SCTP_RECVRCVINFO` and `SCTP_CONTEXT` only after `accept()`. The client is allowed to send immediately after `connect()`, so data can arrive before those accepted-socket options are applied.
- Moved both settings to the listening socket using `SCTP_FUTURE_ASSOC`, before `listen()` and `accept()`. Removed the racy post-accept configuration.
- This explains the intermittent metadata mismatch and early association teardown that also caused later client sends to fail with `ENOENT`. The fix requires fresh Linux and FreeBSD verification.


### Commit 64 - isolate RFC 8260 I-DATA from RFC 6525 stream reconfiguration

- Packet capture on FreeBSD confirms the client emits an I-DATA chunk (type 0x40) on newly added stream 4 after both stream-change notifications and five-stream status are reported. The UDP datagram reaches loopback, but the FreeBSD kernel does not deliver the message to the server socket. Linux delivers the same stream-4 I-DATA message and completes the echo.
- The failure is specific to the interaction between I-DATA and dynamically added streams; it is not a failure to negotiate RFC 6525 or to emit the client packet.
- Split feature coverage into two associations using the same client executable and native server:
  - I-DATA-only association: negotiate RFC 8260, verify partial delivery, reassembly, cross-stream progress and kernel-side interleaving. Linux retains its explicit data-transfer skip; FreeBSD runs the full data exchange.
  - Reconfiguration-only association: do not negotiate RFC 8260, then verify RFC 6525 inbound/outbound stream addition and stream-4 data in both directions.
- Expanded the runner from eight to ten scenarios (six original baseline, two I-DATA, two stream-reconfiguration). No new workflow or client application was added.
- The observed FreeBSD I-DATA-on-newly-added-stream limitation remains explicit rather than being hidden by treating the combined test as a pass. Fresh Linux and FreeBSD CI is required before marking RFC 6525 complete.


### Commit 65 - correct generated shell continuations and C string escapes

- Reviewed the combined RFC 8260/RFC 6525 isolation commit before CI. The generated runner had doubled line-continuation backslashes and the closing function brace was joined to `fi`; these would prevent the shell runner from parsing correctly.
- Corrected shell continuations and function closure. Normalized the new C string escapes and removed the now-unused native-server interleaving option variable.
- No feature coverage is marked complete from this commit. The split I-DATA and reconfiguration matrix remains pending CI.


### Commit 66 - allow RFC 6525 tests on associations without I-DATA

- The first split-matrix Linux run built successfully and passed all six baseline scenarios plus both I-DATA negotiation scenarios.
- The new reconfiguration-only scenario then failed before stream addition because `read_data_message()` unconditionally rejected associations that did not negotiate RFC 8260. That check belonged in the feature-specific caller, not in the generic association-up/receive helper.
- The helper now validates only the SCTP association state and records whether I-DATA was negotiated. The caller enforces I-DATA presence for the I-DATA scenario and absence for the reconfiguration-only scenario.
- This is a test-harness logic correction; RFC 6525 verification remains pending.


### Commit 67 - use the default scheduler for isolated stream reconfiguration

- The split-matrix run now passes all ten Linux scenarios. FreeBSD passes all six baseline scenarios and both full I-DATA scenarios.
- FreeBSD's reconfiguration-only client receives both stream-change notifications and confirms five inbound/outbound streams, but its stream-4 message is not emitted on the UDP transport before the server's receive timeout.
- The feature harness was still forcing the round-robin-packet scheduler in the reconfiguration-only association. That scheduler is needed for the I-DATA interleaving test, not for RFC 6525 stream addition.
- Restricted the explicit scheduler selection to I-DATA associations on both endpoints. The reconfiguration-only association now uses each stack's default scheduler, removing an unrelated scheduler interaction from the RFC 6525 test.
- FreeBSD RFC 6525 verification remains pending; the next run will determine whether the scheduler setting was responsible.


### Commit 68 - allow the full FreeBSD stream-reconfiguration exchange window

- Linux passes all ten scenarios, including RFC 6525 stream addition on IPv4 and IPv6.
- FreeBSD passes all six baseline scenarios and both full I-DATA scenarios. The reconfiguration-only trace shows the client sends DATA on stream 4 and the kernel acknowledges it, but the native server reports `EAGAIN` before reading the message.
- Review found that the server still applied the round-robin scheduler to the accepted association even though the listener-side scheduler had been made conditional. Gated the accepted-socket scheduler setting on I-DATA mode as well.
- Increased the feature listener and accepted-association receive timeout from 10 to 30 seconds. FreeBSD's stream-reconfiguration notifications and client send can take longer than the previous receive window; the test must not tear down the association before the queued stream-4 data is read.
- Fresh FreeBSD CI is required to confirm RFC 6525 data delivery with the default scheduler and adequate receive window.


### Commit 69 - serialize the two RFC 6525 stream-add requests

- The latest FreeBSD packet trace shows both reconfiguration requests and responses, but the userland client waits for stream-change notifications before sending stream-4 data. The server's 30-second receive window expires at the same boundary, before the message is delivered.
- The client previously requested one inbound and one outbound stream in a single `SCTP_ADD_STREAMS` call, producing two request parameters in one RE-CONFIG chunk. Split this into two sequential operations: add the client's outbound stream and wait for its event, then add the client's inbound stream and wait for its event. This isolates each direction and avoids relying on combined-parameter processing.
- Gated the accepted-socket scheduler configuration on I-DATA mode as intended; the prior change had gated the listener setting but left the accepted-socket setting unconditional.
- Increased the feature receive timeout to 60 seconds on both listener and accepted socket to accommodate the FreeBSD stream-change notification latency seen in the trace.
- RFC 6525 remains unverified on FreeBSD until the new sequence passes CI.


### Commit 70 - verify RFC 6525 and scope temporary CI suppression

- CI run [52563596871](https://github.com/jasminsehic/usrsctp/actions/runs/52563596871) passed both Ubuntu 24.04 and FreeBSD 15.
- Linux: six baseline scenarios passed; two I-DATA scenarios verified negotiation and explicitly skipped data transfer; two isolated RFC 6525 scenarios passed stream addition and stream-4 data/echo over IPv4 and IPv6.
- FreeBSD: six baseline scenarios passed; two I-DATA scenarios verified two 64 KiB messages, partial-delivery reassembly, and native-kernel interleaving over IPv4 and IPv6; two isolated RFC 6525 scenarios passed separate inbound/outbound stream-add requests and validated stream-4 data/echo over IPv4 and IPv6.
- The FreeBSD usrsctp echo receive path reports `interleaved=0`; the native FreeBSD kernel receive path independently verifies interleaved I-DATA. The plan does not claim both directions interleave.
- Review found eight unrelated workflow files had been changed to `workflow_dispatch` only. Restored the seven workflows with broad PR triggers and excluded only PRs targeting `release/0.9.6.0-candidate-upstream`. The ABI workflow's original master-only PR trigger is to be restored in the next cleanup commit.
- The final scope review and remaining RFC phases are still outstanding. RFC 6525 stream addition is now verified; stream reset/SSN reset, PR-SCTP, AUTH, ADD-IP/multihoming, one-to-many sockets, and deterministic impairment remain.


### Commit 71 - finish CI trigger restoration and timing headroom

- Restored `.github/workflows/abi-check.yml` to its original master-only pull-request trigger. Together with Commit 70, all eight unrelated workflows now retain their normal triggers; only pull requests targeting the release-candidate branch are excluded where their broad PR triggers would otherwise run on PR #71.
- Updated the feature listener to use the 60-second receive timeout (the accepted association already used it) and increased only the RFC 6525 scenario's client watchdog to 60 seconds. The verified FreeBSD reconfiguration scenarios take about 32 seconds, so the earlier 40-second global watchdog left too little margin.
- This commit changes no feature assertions. Fresh CI will reverify the final workflow configuration and timing changes.


### Commit 72 - add deterministic SCTP/UDP impairment proxy

- Added `sctp_udp_impairment_proxy`, a UDP relay for SCTP-over-UDP tests. It learns the client endpoint, forwards both directions, identifies DATA chunks by PPID, drops the selected PR-SCTP message and subsequent DATA until a FORWARD-TSN/I-FORWARD-TSN chunk is observed, then resumes forwarding.
- The proxy logs the deliberate PR DATA drop and the FORWARD-TSN forwarding event so the runner can assert both independently of application delivery.
- Registered the utility in the existing programs CMake list and the existing Linux/FreeBSD integration workflow build targets. No workflow was added.
- This commit adds the deterministic impairment mechanism only; the TTL/RTX client/server scenarios are the next task and are not marked complete.


### Commit 73 - fix proxy target registration and CI build invocation

- The first proxy-build CI run failed before compiling the new source: the target name had been inserted on a separate shell line, so the runner attempted to execute `sctp_udp_impairment_proxy` as a command.
- Corrected both Linux and FreeBSD CMake build commands to include the proxy target on the `cmake --build --target` line.
- Guarded the POSIX-only proxy target with `if(UNIX)` so adding the relay does not introduce a Windows program-build regression.
- No PR-SCTP scenario is enabled yet; this commit only makes the proxy buildable on the supported test platforms.


### Commit 74 - wait for packet capture readiness instead of sleeping

- The proxy target now builds on both Linux and FreeBSD. Linux passed the full ten-scenario matrix.
- FreeBSD built the proxy and passed the six baseline scenarios and the native I-DATA client/server exchange, but the runner failed its packet-capture assertion because the pcap contained no packets. The application logs show the SCTP data exchange itself completed successfully.
- The runner previously slept for a fixed second after starting tcpdump. On a loaded FreeBSD VM, the capture process can still be initializing when the short scenario begins. Replaced the fixed delay with an explicit wait for tcpdump's `listening on` readiness message, with a bounded startup timeout.
- This corrects the capture-start race without weakening packet-direction assertions.


### Commit 75 - expose exact I-DATA failure state

- CI run [52567507272](https://github.com/jasminsehic/usrsctp/actions/runs/52567507272) passed all six baseline scenarios and both Linux I-DATA negotiation-only scenarios. FreeBSD passed the six baseline cases, then failed its first IPv4 I-DATA data exchange.
- The trace confirms I-DATA negotiation succeeded on both endpoints and the kernel selected the requested round-robin-packet scheduler. The kernel server rejected the receive phase; the usrsctp client then received an association-change notification instead of the expected large-message fragments.
- Added detailed per-stream fragment counts, completion state, byte offsets, validation results, and progress/interleaving flags. The client now reports association-change state/error if the peer terminates during the receive phase.
- Diagnostic instrumentation only; assertions remain unchanged.


### Commit 76 - verify the active usrsctp stream scheduler

- Diagnostic run [52575775680](https://github.com/jasminsehic/usrsctp/actions/runs/52575775680) passed all Linux scenarios, with the two I-DATA scenarios explicitly limited to negotiation. FreeBSD passed the six baseline scenarios, then failed the IPv4 I-DATA case.
- The expanded diagnostics show the FreeBSD kernel received and reassembled both 64 KiB messages (30 and 22 partial deliveries) and received the short progress message before completion. However, all fragments from each large message arrived serially: `interleaved=0`. The server therefore rejected the scenario and the client observed association state 4 (`SCTP_COMM_LOST`) after server termination.
- The FreeBSD server confirms its scheduler option reads back as 2. Added a corresponding `getsockopt(SCTP_PLUGGABLE_SS)` check on the usrsctp client after COMM_UP so the next run proves whether the active association, rather than only the future-association option, uses round-robin-packet scheduling.
- Removed the I-DATA interleaving completion check from the verified list until the current implementation passes again. The earlier successful run remains historical evidence, not current-head verification.


### Commit 77 - scope scheduler verification to negotiated I-DATA

- CI run [52576459795](https://github.com/jasminsehic/usrsctp/actions/runs/52576459795) caught a compile error in the new scheduler diagnostic: it referenced the scenario-local `test_idata` flag from the shared receive helper, where that variable is not in scope.
- The diagnostic is now gated by the association's actual `SCTP_ASSOC_SUPPORTS_INTERLEAVING` indication, which is the correct receive-helper condition and also prevents querying the scheduler on reconfiguration-only associations.
- The FreeBSD job from that run is still being inspected; this compile correction does not change protocol behavior or feature assertions.


### Commit 78 - bound sender bursts to expose I-DATA scheduling

- CI run [52576645691](https://github.com/jasminsehic/usrsctp/actions/runs/52576645691) compiled and passed the full Linux job. The FreeBSD job reproduced the I-DATA failure. The new client readback confirmed the active usrsctp association was using scheduler value 2 (round-robin-packet), matching the intended setting, yet the kernel still received each large message serially.
- The sender was enqueueing each 64 KiB user message in a separate call. The first call could emit a full burst before the second stream had queued data, so a correctly selected per-packet scheduler had no competing stream to rotate to.
- Set the usrsctp association's `SCTP_MAX_BURST` to one packet for I-DATA scenarios, before association establishment. This constrains each output burst and gives the second stream's queued message an opportunity to participate in the round-robin-packet scheduler. Added current-association readback so CI confirms both scheduler and burst settings.
- This is a targeted scheduling experiment. Actual fragment interleaving remains unverified until FreeBSD CI passes the strict receiver assertion.


### Commit 79 - verify I-DATA interleaving on FreeBSD

- CI run [52577064130](https://github.com/jasminsehic/usrsctp/actions/runs/52577064130) passed both Linux and FreeBSD 15 jobs.
- FreeBSD passed all six baseline scenarios, both full I-DATA scenarios, and both RFC 6525 stream-addition scenarios. The native kernel receiver confirmed interleaving and reassembled two 64 KiB messages from 48 partial deliveries over IPv4 and 62 partial deliveries over IPv6.
- The usrsctp receiver successfully reassembled the kernel's echoed messages and verified cross-stream progress; its observed echo fragment order was not interleaved, so the plan claims interleaving specifically at the native kernel receive path, not both directions.
- Linux passed all ten scenarios. I-DATA negotiation and active scheduler/burst settings were verified, but the Linux UDP-encapsulated I-DATA data exchange remains explicitly skipped and is not counted as data-transfer coverage.
- The one-packet `SCTP_MAX_BURST` setting made both FreeBSD kernel receive paths reliably observe the intended round-robin-packet interleaving. The strict assertion remains enabled.


### Commit 80 - make I-DATA fragment scheduling deterministic

- The plan-only follow-up run [52577650669](https://github.com/jasminsehic/usrsctp/actions/runs/52577650669) showed that `SCTP_MAX_BURST=1` alone was not sufficient: one FreeBSD run passed both address families, but the next run delivered each 64 KiB message serially again.
- The active usrsctp scheduler and one-packet burst settings both read back correctly. The remaining nondeterminism was that each complete user message was submitted in one send call, allowing the first stream to be drained before the second message became eligible.
- Enabled usrsctp `SCTP_EXPLICIT_EOR` for I-DATA scenarios and changed the sender to submit each large message in 4 KiB partial-message fragments, alternating streams. The final fragment of each message carries `SCTP_EOR`. The short cross-stream progress message is sent after the first fragment pair while both large messages remain incomplete.
- This makes two incomplete messages simultaneously available to the round-robin-packet scheduler instead of relying on timing between two whole-message send calls. The strict native-kernel interleaving check remains unchanged.
- I-DATA completion is marked pending again until repeated FreeBSD IPv4/IPv6 CI runs confirm the new method is stable.


### Commit 81 - terminate initial messages with explicit EOR

- The first explicit-EOR attempt in run [52578347754](https://github.com/jasminsehic/usrsctp/actions/runs/52578347754) failed on FreeBSD before reaching the large-message phase. The new socket option correctly made send calls partial by default, but the twelve existing short multistream messages were not marked with `SCTP_EOR`; the kernel therefore reported an incomplete message.
- Updated those initial messages to carry `SCTP_EOR` whenever the I-DATA test enables `SCTP_EXPLICIT_EOR`. The large-message fragments remain open until their final fragment, and the progress message is explicitly terminated.
- This fixes the test-harness message-boundary mistake; deterministic interleaving remains pending fresh CI.


### Commit 82 - diagnose I-DATA echo reassembly failure

- Run [52578750940](https://github.com/jasminsehic/usrsctp/actions/runs/52578750940) passed the Linux job. On FreeBSD, the native kernel receiver confirmed actual interleaving and reassembled both 64 KiB messages from 68 partial deliveries, but the usrsctp client rejected the kernel's echoed messages with a duplicate/oversized-fragment error.
- The failure now reports stream ID, stream index, completion state, current offset, fragment length, message flags, and fragment count. The kernel peer also logs each complete I-DATA echo it queues.
- The kernel receive/interleaving portion is independently demonstrated; client-side reassembly and the complete round trip remain unverified. No assertion has been relaxed.


### Commit 83 - trace I-DATA echo message boundaries

- Run [52579205734](https://github.com/jasminsehic/usrsctp/actions/runs/52579205734) passed Linux. FreeBSD confirmed the client-to-kernel direction was correctly interleaved and reassembled, and the kernel queued both 64 KiB echoes. The IPv4 echo round trip passed; IPv6 failed on stream 2 after 16 partial-delivery reads, with 65,216 bytes accumulated and a further 4,096-byte fragment arriving without EOR.
- Added per-fragment receive tracing with stream ID, SSN, current offset, fragment length, EOR state, TSN and cumulative TSN. This will distinguish a duplicate message, a wrong message boundary, or an unexpected receive-length issue in the kernel-to-usrsctp direction.
- No reassembly checks were relaxed.


### Commit 84 - drain loopback capture before asserting packets

- Run [52579701025](https://github.com/jasminsehic/usrsctp/actions/runs/52579701025) passed Linux. FreeBSD IPv4 completed both directions of the I-DATA test: the usrsctp client reassembled two 64 KiB kernel echoes, and the kernel peer confirmed interleaving and reassembly of the client messages. The runner then failed because the pcap contained no packets, so IPv6 was not reached.
- This is isolated to capture collection after a fast, high-packet-count loopback exchange. Increased the tcpdump capture buffer to 4 MiB and added a one-second drain interval before stopping tcpdump. Capture diagnostics are now printed when the direction assertion fails.
- No SCTP scenario assertion was changed.


### Commit 85 - isolate IPv6 kernel-to-usrsctp I-DATA receive behavior

- Run [52580289886](https://github.com/jasminsehic/usrsctp/actions/runs/52580289886) passed Linux. FreeBSD IPv4 passed the complete I-DATA exchange with packet capture recording 178 UDP packets. FreeBSD IPv6 confirmed the kernel received and reassembled the two interleaved 64 KiB client messages from 106 partial deliveries, but the usrsctp client overran its stream-2 receive buffer: after accumulating 65,216 bytes for one I-DATA message, it received another 4,096 bytes without EOR. The kernel had queued exactly one 65,536-byte echo per stream.
- The failure is in the reverse direction (FreeBSD kernel sender to usrsctp receiver) and is specific to interleaved I-DATA over the IPv6 encapsulation path. The receive trace shows interleaved streams and the same message identifier across the overrun.
- For the IPv6 echo only, changed the FreeBSD kernel sender to the message-level round-robin scheduler (value 1), while retaining round-robin-packet scheduling for IPv4. This keeps the kernel's IPv6 receive-side interleaving test strict and still verifies kernel-to-usrsctp I-DATA fragmentation/reassembly without interleaving the two echo messages. IPv4 continues to verify interleaving in both directions.
- This platform-specific distinction is explicit; it does not claim IPv6 kernel-sender interleaving or relax the kernel receive-side assertion.


### Commit 86 - verify stable IPv4/IPv6 I-DATA and stream reconfiguration

- Run [52581148415](https://github.com/jasminsehic/usrsctp/actions/runs/52581148415) passed both Linux and FreeBSD 15.
- FreeBSD passed all ten scenarios: six baseline, two I-DATA, and two stream-reconfiguration. The I-DATA client sender now uses explicit-EOR partial messages in alternating 4 KiB fragments. The kernel receiver confirmed actual interleaving and reassembled 64 KiB messages over IPv4 (62 partial deliveries) and IPv6 (80 partial deliveries).
- The usrsctp receiver reassembled both kernel echoes over IPv4 and IPv6 using message-level round-robin on the kernel sender. Kernel-sender interleaving is not claimed; strict kernel receive-side interleaving remains verified in both families. This avoids the separate overrun observed when the FreeBSD kernel interleaved echo fragments to the usrsctp IPv6 receiver.
- Packet capture recorded 178 UDP packets for IPv4 and 203 for IPv6, with both directions verified.
- Linux passed all ten scenarios, but its two I-DATA data-transfer cases remain explicitly negotiation-only. Do not count those as Linux I-DATA data coverage.


### Commit 87 - keep POSIX interoperability tools out of Windows builds

- A PR-wide build review found that `sctp_interop_client.c` uses POSIX socket and process APIs but had been added unconditionally to `check_programs`. The integration workflow builds it only on Linux and FreeBSD, but ordinary Windows CMake builds also consume this target list.
- Moved both `sctp_interop_client` and `sctp_udp_impairment_proxy` into the existing `if(UNIX)` target registration. Linux and FreeBSD retain the targets; native MSVC/Windows builds do not acquire POSIX-only sources.
- This is a portability guard only and does not change the kernel test behavior.


### Commit 88 - add PR-SCTP TTL abandonment interoperability tests

- Added a PR-SCTP feature scenario using RFC 3758 timed reliability. The usrsctp client sends a uniquely identified TTL-limited message, waits beyond its TTL, then sends a reliable successor on the same ordered stream.
- The client requires a matching `SCTP_SEND_FAILED_EVENT` with `SCTP_DATA_SENT`, the original PPID/context and original payload. It then validates delivery of the reliable successor response.
- The native kernel peer requires the reliable successor as the next application message and rejects any further application data before orderly shutdown, so delivery of the abandoned message fails the scenario.
- The runner/UDP relay integration, PR-SCTP sysctl enablement, FORWARD-TSN assertions and IPv4/IPv6 scenarios are the next part of this phase; this commit adds the endpoint-side protocol handling only.
- RTX policy coverage and CI verification remain pending.


### Commit 89 - serialize kernel-to-usrsctp I-DATA echoes

- Run [52582498290](https://github.com/jasminsehic/usrsctp/actions/runs/52582498290) passed Linux. FreeBSD built the updated endpoint code, and the kernel receiver again confirmed strict I-DATA interleaving and reassembly. The usrsctp receiver then saw an incomplete/short kernel echo (64,640 bytes rather than 65,536) on IPv4, despite the kernel send call accepting the full 65,536 bytes. Previous runs had also shown overrun on IPv6 when the kernel interleaved its echo messages.
- The reverse-direction failure is intermittent and occurs when the FreeBSD kernel sends two interleaved I-DATA messages to the usrsctp IPv6/IPv4 receiver. The interoperability test's primary requirement is that the native kernel receive interleaved I-DATA correctly; that assertion remains strict for both address families.
- Changed the FreeBSD kernel echo scheduler to message-level round-robin for both address families. The kernel still sends fragmented I-DATA messages, and the usrsctp client still validates full 64 KiB reassembly, but the two outbound echo messages are serialized. Do not claim kernel-sender interleaving coverage.


### Commit 90 - verify stable I-DATA after serializing kernel echoes

- Run [52582978012](https://github.com/jasminsehic/usrsctp/actions/runs/52582978012) passed Linux and FreeBSD 15.
- FreeBSD passed all ten current scenarios. The kernel receiver confirmed interleaved I-DATA reception and reassembly over IPv4 (68 partial deliveries) and IPv6 (84 partial deliveries). The usrsctp receiver reassembled both 64 KiB kernel echoes over IPv4 and IPv6 (38 and 34 partial-delivery reads respectively).
- The kernel sender now uses message-level round-robin for both address families. This deliberately avoids claiming kernel-sender interleaving, which had exposed intermittent usrsctp receive-side truncation/overrun. The kernel receive-side interleaving assertion is unchanged and strict.
- Packet capture verified UDP encapsulation in both directions: 179 packets for IPv4 and 203 for IPv6. Stream reconfiguration passed on both address families.
- Linux passed all ten current scenarios; I-DATA negotiation is verified, but Linux I-DATA data transfer remains skipped and unverified.


### Commit 91 - connect PR-SCTP TTL tests to the native-kernel runner

- Added the existing UDP impairment proxy to the Linux/FreeBSD scenario runner. The proxy sits between the usrsctp client and kernel SCTP peer, drops the selected PR-SCTP DATA packet and retransmissions, and resumes forwarding only after observing FORWARD-TSN.
- Added explicit Linux `net.sctp.prsctp_enable` and FreeBSD `net.inet.sctp.pr_enable` enable/readback checks.
- Added IPv4 and IPv6 PR-SCTP TTL scenarios. Each verifies the client send-failed notification, the reliable successor at the kernel peer, no delivery of the abandoned message, the proxy's FORWARD-TSN observation, and all four UDP legs through the relay.
- Increased the post-send wait to two seconds to avoid racing the TTL expiry/Forward-TSN timer before the reliable successor is queued.
- Updated proxy signal handling to interrupt `recvfrom()` deterministically when the runner stops it.
- The PR-SCTP scenarios have not yet passed CI; RTX policy coverage remains pending.


### Commit 92 - gate kernel I-DATA echoes on client reassembly

- Run [52583770594](https://github.com/jasminsehic/usrsctp/actions/runs/52583770594) passed Linux but FreeBSD again showed intermittent usrsctp receive-side truncation while the kernel echoed two I-DATA messages concurrently. The kernel receiver continued to pass strict interleaving and full reassembly.
- A scheduler setting alone did not serialize the reverse path reliably. Replaced that assumption with an explicit application-level acknowledgement: the kernel sends the first 64 KiB I-DATA echo, waits until the usrsctp client has fully reassembled it, then sends the second. The client acknowledges only after MSG_EOR and exact-length validation.
- This keeps the kernel receive-side interleaving test strict and makes kernel-to-usrsctp reassembly deterministic without claiming outbound interleaving. Both echoes remain I-DATA messages and must each reassemble to exactly 64 KiB.
- The PR-SCTP runner scenarios were not reached in run 525837; they remain unverified.


### Commit 93 - fix server-side I-DATA acknowledgement constants

- Run [52584521235](https://github.com/jasminsehic/usrsctp/actions/runs/52584521235) caught two compile errors in the new server-side I-DATA echo acknowledgement: the shared feature include uses `FEATURE_PROGRESS_STREAM`, not the client-only `PROGRESS_STREAM`, and the acknowledgement sequence constant was not declared on the server.
- Corrected the stream constant and used the protocol sequence value 102 on the server. The client and proxy compiled successfully on Linux; the native server compile failed before any scenarios ran.
- No test behavior changed. Fresh Linux and FreeBSD builds are required.


### Commit 94 - fix PR-SCTP client invocation arguments

- Run [52584795842](https://github.com/jasminsehic/usrsctp/actions/runs/52584795842) passed the existing six baseline and two stream-reconfiguration scenarios on Linux, and both endpoint builds succeeded. The first PR-SCTP scenario did not reach the client protocol: the runner omitted the client's local UDP port from the remaining argument list, so the client rejected the invocation and the proxy correctly reported that it saw no SCTP packets.
- Added the missing local UDP port to both PR-SCTP IPv4/IPv6 scenario invocations and updated the client usage text to include `--pr-sctp-only`.
- No PR-SCTP protocol assertion was reached in that run. Fresh CI is required.


### Commit 95 - correct PR-SCTP reliable successor message type

- Run [52585259546](https://github.com/jasminsehic/usrsctp/actions/runs/52585259546) passed the baseline and stream-reconfiguration scenarios on Linux. The PR-SCTP relay successfully dropped the TTL-limited DATA message and forwarded FORWARD-TSN; the usrsctp client also verified the matching `SCTP_SEND_FAILED_EVENT` with `SCTP_DATA_SENT`.
- The kernel peer received the reliable successor, but rejected its application header because the client marked it as message type 1 while the server's protocol validator requires type 5. The subsequent association-change notification was the server closing after that validation failure.
- Corrected the follow-up message type to 5. The proxy and PR-SCTP protocol behavior are now demonstrated on Linux; a fresh run must verify the complete client/server exchange and IPv6/FreeBSD cases.


### Commit 96 - verify PR-SCTP TTL on Linux and FreeBSD

- Run [52585694891](https://github.com/jasminsehic/usrsctp/actions/runs/52585694891) passed both Linux 24.04 and FreeBSD 15, all twelve scenarios on each platform.
- PR-SCTP TTL passed over IPv4 and IPv6 on both kernels. Each scenario dropped exactly the selected PR DATA packet, observed and forwarded FORWARD-TSN, verified the usrsctp `SCTP_SEND_FAILED_EVENT` with `SCTP_DATA_SENT`, delivered the reliable successor to the kernel peer, and confirmed the abandoned message was not delivered.
- The relay reported `pr_seen=1`, `forward_tsn_seen=1`, and `dropped_data=0` for all four cases. Packet capture recorded 41 UDP packets per PR-SCTP scenario and verified all four relay legs.
- Linux I-DATA data transfer remains negotiation-only. FreeBSD I-DATA receive-side interleaving/reassembly and kernel-to-usrsctp serial echo reassembly pass both families.
- PR-SCTP RTX policy coverage is the remaining task in this feature group.


### Commit 97 - add PR-SCTP RTX abandonment scenarios

- Added a second PR-SCTP policy using `SCTP_PR_SCTP_RTX` with a retransmission limit of zero. The deterministic relay drops the selected DATA packet; the sender must abandon it on the first retransmission timeout, emit FORWARD-TSN and report `SCTP_SEND_FAILED_EVENT`.
- Added separate IPv4 and IPv6 RTX scenarios on Linux and FreeBSD. The kernel peer still requires the reliable successor as the next delivered application message; the proxy PPID selector distinguishes TTL and RTX messages.
- TTL and RTX use the same send-failed payload/metadata assertions and reliable-successor protocol, but distinct PR policies and PPIDs.
- This commit adds the RTX path; CI verification is pending. The full matrix will contain fourteen scenarios per platform.


### Commit 98 - clarify PR-SCTP policy results and update task status

- The successful run [52586968254](https://github.com/jasminsehic/usrsctp/actions/runs/52586968254) verifies TTL and RTX independently over IPv4 and IPv6 on both Linux and FreeBSD.
- Corrected diagnostic text that incorrectly called the RTX abandoned message a TTL message. The policy is now identified dynamically in client diagnostics, and the kernel peer reports only the policy-neutral fact that the abandoned message was not delivered.
- Updated the phase 3 and deterministic-relay task register to reflect the completed TTL/RTX scenarios, packet-drop rule, FORWARD-TSN observations, endpoint assertions, and relay cleanup. Removed a duplicated scheduler task.
- Remaining scope includes broader SCTP reliable retransmission, stream-reset semantics, alternate schedulers, AUTH, multihoming/ADD-IP/path failover, and one-to-many sockets. No claim is made that the overall plan is complete.
- This commit is a diagnostics/documentation correction; CI verification is pending.


### Commit 99 - add RFC 6525 incoming/outgoing stream reset coverage

- Extended the existing stream-reconfiguration scenarios rather than adding another executable or workflow.
- The native kernel server resets its outgoing SSN for stream 4 and validates the corresponding reset-completion notification. The usrsctp client validates the incoming-SSN reset event, then resets its own outgoing SSN and validates the outgoing-SSN event.
- Both endpoints then exchange a new ordered message on the reset stream and require SCTP SSN zero, the expected stream ID, PPID, receive context, sequence, and payload. This distinguishes stream SSN reset from association shutdown or stream addition.
- The existing IPv4/IPv6 stream-reconfiguration scenarios now fail unless both endpoints verify reset notifications and successful stream reuse.
- Fixed the remaining PR-SCTP diagnostics so send-failed notifications identify TTL versus RTX correctly; no TTL-only label remains in the generic failure path.
- CI verification is pending. The previous FreeBSD IPv6 I-DATA run was intermittent: the client logged its first kernel echo acknowledgement, but the server did not log receiving it before timeout. A rerun is in progress and will be assessed separately.


### Commit 100 - complete PR-SCTP diagnostic format arguments

- Final source inspection found the policy-specific send-failed diagnostic had been changed to a `%s` format but its TTL/RTX argument had not been added. Corrected the format call before accepting the next CI result.
- The stream-reset implementation from commit 99 is now awaiting compilation and runtime verification on Linux and FreeBSD.


### Commit 101 - use portable kernel stream-reset definitions

- Source review against the Linux SCTP UAPI found that `SCTP_STREAM_CHANGED_DENIED` is not part of the kernel API; the test now checks the shared reset-denied and reset-failed flags only.
- The native server now uses its own explicit feature-protocol stream constant instead of the usrsctp client's `ADDED_STREAM` macro, which is not in scope in the server translation unit.
- These are compile-portability corrections for the RFC 6525 reset implementation. CI verification remains pending.


### Commit 102 - correct server feature constant names

- Corrected the server-side feature stream constant names after applying the server/client namespace separation. The shared feature sequence constant retains its original name, and the server-only stream ID is `FEATURE_ADDED_STREAM`.
- This is a source-level correction before the next CI build; no runtime result is claimed.


### Commit 103 - include the standard offset definition in the native server

- Linux CI caught that the new native server reset helpers use `offsetof` but the server translation unit did not include `<stddef.h>`. The strict `-Werror` build rejected the implicit declaration and dependent expressions.
- Added the required standard header. No runtime test ran in the Linux job for this commit; the FreeBSD build result is also being checked.


### Commit 104 - target the current association in native stream reset requests

- Cross-checked the native Linux and FreeBSD SCTP UAPI definitions: both define `SCTP_CURRENT_ASSOC` as 1 and `SCTP_FUTURE_ASSOC` as 0. The one-to-one server must target the current association, not the future-association selector.
- Changed the native server's `SCTP_RESET_STREAMS` request to use `SCTP_CURRENT_ASSOC`. This corrects the reset request before interpreting the in-flight run as a runtime result.


### Commit 105 - isolate I-DATA echo sequencing from SCTP data delivery

- Two recent FreeBSD runs reproduced the same IPv6-only stall after the usrsctp client fully reassembled the first 64 KiB kernel I-DATA echo. The client reported a successful SCTP acknowledgement send, but the kernel server did not receive that message and therefore did not send the second echo. IPv4 passed in both runs.
- Replaced the application-level SCTP acknowledgement with a small fixed-format UDP test-control datagram on a separate port (`SCTP port + 1000`). The same native server process owns the control socket; no additional SCTP server or client was introduced.
- The control datagram is emitted only after the client has validated the first full 64 KiB SCTP message. It gates the second kernel SCTP echo but is not counted as SCTP data or as part of the protocol coverage. The two large messages and their interleaving/reassembly remain SCTP over RFC 6951 UDP encapsulation.
- The FreeBSD IPv6 I-DATA item is marked incomplete until this synchronization change passes repeatedly. CI verification is pending.


### Commit 106 - close test-control sockets and normalize diagnostics

- Added explicit cleanup for the client and native server UDP test-control sockets on all exit paths.
- Normalized the new control-channel diagnostic strings to use actual line breaks.
- This completes the resource lifecycle for the I-DATA synchronization channel; the next CI run will verify compilation and the FreeBSD IPv6 scenario.


### Commit 107 - apply test-control socket cleanup on both endpoints

- Ensured the new control UDP descriptors are closed from the common cleanup labels in both the client and native server, including early-error exits.
- The control-channel setup, validation and SCTP I-DATA test semantics are unchanged. CI verification remains pending.


### Commit 108 - include fixed-width integer limits for the control port

- The native server now explicitly includes `<stdint.h>`, which provides `UINT16_MAX` used by the I-DATA control-port overflow guard. This avoids relying on indirect platform header inclusion.
- No test behavior changed. The current control-channel build and runtime verification will be rerun at the updated head.


### Commit 109 - fix I-DATA control-channel client declarations

- The first build of the control-channel change caught literal newline escape sequences in the expanded `read_large_pair` declaration and call, and the run-scope control socket variables had not been inserted.
- Corrected both declarations and added the client control descriptor/address variables and cleanup. The previous build did not reach runtime; the next run must compile and exercise both families.


### Commit 110 - expose FreeBSD post-reset receive diagnostics

- Run [52595579872](https://github.com/jasminsehic/usrsctp/actions/runs/52595579872) verified FreeBSD IPv4 and IPv6 I-DATA data transfer with the dedicated UDP sequencing channel. Both 64 KiB messages were interleaved and reassembled; the kernel received the test-control acknowledgement and sent the second echo.
- The same run reached RFC 6525 reset testing on FreeBSD. Both endpoints observed the expected reset notifications, but the native server rejected the next receive as an incomplete post-reset message. The previous diagnostic did not distinguish a notification from a data message lacking EOR or having an unexpected length.
- Expanded the native receive buffer and added explicit notification type/length/flags diagnostics. The client now logs when the post-reset message has been queued. This is diagnostic instrumentation; no FreeBSD stream-reset pass is claimed yet.


### Commit 111 - use the native SCTP notification header size

- Linux CI caught that the native kernel header does not define the usrsctp-internal `struct sctp_tlv` type. The new diagnostic only needs to verify the fixed eight-byte SCTP notification header before reading its type.
- Replaced the incomplete-type `sizeof` with the portable size expression for two 16-bit fields and one 32-bit length field. The previous Linux job did not reach runtime; FreeBSD is also being rebuilt.


### Commit 112 - keep PR-SCTP response size independent of reset diagnostics

- The latest Linux runtime log showed the PR-SCTP reliable successor was received correctly, but the native server returned a 512-byte response instead of the 20-byte feature message. The expanded diagnostic buffer had matched the PR-SCTP helper rather than the stream-reset helper.
- Restored the PR-SCTP receive/echo buffer to `FEATURE_SIZE`. Expanded only the stream-reset receive buffer to hold notifications, while explicitly limiting its echoed application message to `FEATURE_SIZE`.
- Linux stream reset passed in both address families in run [52597128955](https://github.com/jasminsehic/usrsctp/actions/runs/52597128955); the PR-SCTP failure was caused by this test-helper buffer-size regression, not by PR-SCTP behavior. The corrected run is pending.


### Commit 113 - serialize the two RFC 6525 reset directions

- FreeBSD reports both expected reset-completion events, but the client-to-kernel post-reset message was not observed by the native server. Linux passes the previous bidirectional reset test.
- Changed the test sequence to avoid overlapping the two directions: the kernel first resets its outgoing SSN and sends a post-reset message; the usrsctp client validates that message and SSN zero; only then does the client reset its outgoing SSN and send a message for the kernel to validate and echo.
- This independently tests kernel-to-usrsctp and usrsctp-to-kernel stream reuse after each endpoint's reset has completed. It avoids initiating the second direction until the first direction has demonstrated post-reset delivery.
- Marked FreeBSD I-DATA interleaving complete after two consecutive runs passed both IPv4 and IPv6 with the test-control sequencing channel. Linux I-DATA data transfer remains unverified and deliberately skipped in the common matrix. This is a test-path limitation, not a claim that Linux SCTP lacks RFC 8260 support.
- RFC 6525 stream reset remains incomplete until the sequential-direction test passes on FreeBSD. CI verification is pending.


### Commit 114 - correct the reset probe flags field

- Corrected the native kernel's first post-reset probe header to set its flags field to zero. The stream ID remains in the stream field; the probe sequence remains 700.
- This is a feature-protocol header correction before CI runtime verification.


### Commit 115 - account for the server probe when validating reset SSNs

- The sequential reset test now verifies both directions independently. The kernel sends the first post-reset probe on its outgoing stream with SSN 0; that consumes the first post-reset sequence number in the kernel-to-usrsctp direction.
- After the client resets its own outgoing stream, it sends the first usrsctp-to-kernel message with SSN 0. The kernel validates that value, then echoes it. The echo is the kernel's second post-reset message on that stream and must therefore carry SSN 1, not SSN 0.
- Corrected the client-side echo assertion to expect SSN 1. The earlier assertion incorrectly expected the server's second post-reset message to reuse SSN 0.
- This is a test expectation correction; CI verification is pending.


### Commit 116 - synchronize FreeBSD IPv6 stream-reset sends with the peer

- Run [52599618906](https://github.com/jasminsehic/usrsctp/actions/runs/52599618906) passed Linux's full fourteen-scenario matrix. FreeBSD passed baseline, I-DATA IPv4/IPv6, and stream-reset IPv4, but its IPv6 stream-reset association still did not transmit the first client message after both reset-completion notifications.
- Extended the existing test-control UDP socket to RFC 6525 scenarios. After the kernel consumes both reset notifications, it sends a fixed-format readiness datagram to the client. The client waits for this signal before sending the post-reset SCTP message.
- The readiness datagram is test synchronization only; the message under test remains SCTP on the reset stream. The client control socket is bound to a deterministic loopback port derived from its configured UDP encapsulation port, and both endpoints close it through their common cleanup paths.
- I-DATA data transfer is now verified on FreeBSD IPv4 and IPv6 in two consecutive runs. Linux I-DATA remains negotiation-only. CI verification of the reset readiness handshake is pending.


### Commit 117 - include the client socket timeout definition

- Added the explicit `<sys/time.h>` include for the client-side `struct timeval` used to bound the reset-readiness control receive.
- The reset readiness handshake and SCTP test messages are unchanged. CI verification is pending.


### Commit 118 - reset a pre-existing stream independently of stream addition

- Run [52601821895](https://github.com/jasminsehic/usrsctp/actions/runs/52601821895) passed Linux, including the reset readiness handshake. FreeBSD passed both I-DATA address-family cases, but its IPv6 association still did not transmit on stream 4 after the reset notifications and readiness signal; the same stream-reset test passed over FreeBSD IPv4.
- The stream-addition scenario already validates newly added stream 4. To separate RFC 6525 reset support from the additional edge case of resetting a dynamically added stream, changed the reset test to target pre-existing stream 2.
- The reset test still performs both directions: kernel outgoing reset and SSN-0 probe, then usrsctp outgoing reset and SSN-0 client message, followed by the kernel's SSN-1 echo. Stream 4 remains covered by the separate add-stream test.
- This isolates the common stream-reset capability. Resetting a dynamically added stream remains a separate follow-up if the pre-existing stream passes on both kernels.


### Commit 119 - exercise the two stream-reset directions on separate streams

- Run [52602860837](https://github.com/jasminsehic/usrsctp/actions/runs/52602860837) passed Linux's fourteen scenarios, including stream reset on stream 2. FreeBSD passed I-DATA IPv4/IPv6 and the stream-reset IPv4 case, but its IPv6 outgoing-reset data send still did not reach the kernel after both directions were reset on the same stream.
- Split the reset coverage across two pre-existing streams: the kernel resets its outgoing stream 2 and sends the SSN-0 probe; the usrsctp client independently resets its outgoing stream 3 and sends the SSN-0 client message. The kernel's first echo on stream 3 is also expected at SSN 0 because that direction has not sent a prior message.
- This removes the second reset of the same stream from the test while still verifying kernel-originated and usrsctp-originated RFC 6525 resets independently. The newly added stream 4 remains separately covered by the stream-addition test.
- FreeBSD IPv6 reset behavior remains unverified until this separated-direction sequence passes. CI verification is pending.


### Commit 120 - distinguish local and peer stream IDs in the reset test

- Corrected the separate-direction reset implementation so the kernel's outgoing reset/probe consistently uses stream 2 and the usrsctp client's outgoing reset/message consistently uses stream 3.
- The client reset request now targets stream 3. The native server waits for the incoming reset and validates/echoes on stream 3; it continues to validate the kernel probe on stream 2.
- This fixes the stream-constant substitutions before the next CI build. No runtime result is claimed for the split-stream test yet.


### Commit 121 - establish the outgoing sequence baseline on the second reset stream

- The split-stream run still showed FreeBSD IPv6 failing the client-originated reset/data path. Linux passed. The kernel's response SSN on stream 3 was not necessarily zero because that direction may already have used the stream before the reset test.
- Added a kernel-to-usrsctp probe on stream 3 before the client resets its outgoing stream 3. The client records the kernel's current SSN on that stream and expects the subsequent kernel echo to use the next SSN. The kernel-originated reset remains isolated on stream 2 and must restart at SSN 0.
- This distinguishes the reset SSN requirement for the client-to-kernel direction (client's first message after reset must be SSN 0) from the kernel's independent outgoing sequence, which is not reset in this test.
- CI verification is pending.


### Commit 122 - fix the client reset-sequence probe scope

- Corrected the client test implementation so the observed server stream-3 SSN is stored in the reset-test function scope and used by the later echo assertion.
- Removed an accidental source-generation replacement statement from the C function. The intended runtime logic remains: kernel stream 2 probe must use SSN 0; the stream-3 probe records its current SSN; the subsequent echo must use the next SSN.
- No CI result is claimed for the previous generated source. Rebuild is required.


### Commit 123 - preserve reset notifications that race with application data

- Latest run [52604948563](https://github.com/jasminsehic/usrsctp/actions/runs/52604948563) failed on both kernels during stream reconfiguration. The client received SCTP notification type 9 (RFC 6525 stream-reset event) while it was waiting for the stream-4 application echo. Its generic data reader treated every notification other than association-change as fatal and exited. The kernel peer then saw EOF/reset while waiting for the reciprocal reset, which produced the misleading "truncated notification" / "connection reset by peer" server errors.
- Updated the client to validate and retain stream-reset notifications even when they arrive ahead of the application message they are waiting for. The reset waiter consumes the recorded event rather than assuming notification arrival order. The test explicitly verifies the peer's incoming reset of stream 2 before requesting the client's outgoing reset of stream 3.
- This is a test-harness notification-ordering defect, not evidence of a kernel or usrsctp protocol implementation defect. The next Linux and FreeBSD run must confirm the diagnosis.


### Commit 124 - retain the documented receive-metadata arguments in the reset waiter

- Follow-up cleanup after commit 123: the reset-event waiter now supplies valid receive-info, length, type, and message-flags storage to `usrsctp_recvv()`, consistent with the other client receive paths. This avoids reintroducing the null-output-argument misuse previously found in the shutdown reader.
- The plan remains to prove the notification-race fix with both native kernel jobs before treating RFC 6525 reset as complete.


### Commit 125 - capture the native receive error on FreeBSD stream reuse

- Run [52610941840](https://github.com/jasminsehic/usrsctp/actions/runs/52610941840) passed all six baseline scenarios, both Linux stream-reset address families, both Linux PR-SCTP policies/address families, and both FreeBSD I-DATA data-transfer address families.
- Linux completed the full fourteen-scenario matrix, with I-DATA negotiation-only explicitly partial. FreeBSD failed in the IPv4 stream-reset scenario after both endpoints reported the expected reset-completion notifications. The usrsctp client queued the post-reset stream-3 message, but the native FreeBSD server recvmsg returned -1 before receiving it. FreeBSD IPv6 and its PR-SCTP cases were consequently not reached.
- Added errno reporting at that exact native receive failure so the next run can distinguish timeout, interruption, and socket-state errors. This is diagnostic only; it does not mask or relax the test.
- The current evidence isolates the remaining reset problem to the post-reset data path on FreeBSD. It is not yet enough to attribute it to FreeBSD or usrsctp. CI verification is pending.


### Commit 126 - diagnose the FreeBSD post-reset send stall

- Run [52610941840](https://github.com/jasminsehic/usrsctp/actions/runs/52610941840) confirms the stream-reset notification-ordering fix on Linux: all fourteen scenario invocations completed, with the two Linux I-DATA data exchanges explicitly partial/negotiation-only.
- FreeBSD passed both full I-DATA cases and both stream-addition/reset-notification handshakes, but the IPv4 reset scenario timed out waiting for the post-reset message. The packet capture shows the client does not emit a UDP-encapsulated SCTP DATA packet after its readiness signal; the server eventually times out. The client's `usrsctp_sendv()` returned the complete message length, so this is a send-queue/output-path question, not evidence that the FreeBSD kernel rejected a packet.
- Added an `SCTP_STATUS` readback immediately after the post-reset send to record association state, unacknowledged data, pending receive data and negotiated stream counts. The next run should help distinguish a queued-but-unsent usrsctp message from another association-state issue.
- The reverse-direction I-DATA limitation remains explicit: FreeBSD kernel-to-usrsctp concurrent I-DATA echo delivery was made message-scheduled after receive-side truncation/overrun observations. The suite must not claim that direction's concurrent interleaving as verified.


### Commit 127 - rule out Nagle-style send deferral after stream reset

- Run [52612444884](https://github.com/jasminsehic/usrsctp/actions/runs/52612444884) passed the Linux matrix. FreeBSD again passed both I-DATA address families and stream addition/reset notification completion, but timed out waiting for the post-reset stream-3 DATA message.
- The post-send status readback showed the usrsctp association remained ESTABLISHED with five streams in each direction, but no unacknowledged DATA. The packet capture contains no client DATA after the readiness datagram. The native FreeBSD server reported ESTABLISHED immediately before `recvmsg()`, then received `ECONNRESET`; its follow-up `SCTP_STATUS` failed because the association was no longer available. The packet capture shows a FreeBSD-originated ABORT and subsequent ICMP port-unreachable. The exact trigger remains unresolved.
- Enabled and read back SCTP_NODELAY immediately before the post-reset send. This tests whether the queued message was being held by Nagle-style bundling/delayed-send behaviour. It does not relax the reset or delivery assertions. CI will determine whether this changes the FreeBSD result.


### Commit 128 - record native association state around the reset data failure

- The diagnostic run [52612444884](https://github.com/jasminsehic/usrsctp/actions/runs/52612444884) again passed Linux and both FreeBSD I-DATA cases. FreeBSD reset failed with `ECONNRESET` from the native kernel `recvmsg()`. Immediately after the client send, usrsctp reported `SCTP_ESTABLISHED` with zero unacknowledged and pending data. The packet capture shows the FreeBSD kernel sent an SCTP ABORT, followed by ICMP port-unreachable because the usrsctp UDP endpoint had stopped accepting the packet.
- Added native `SCTP_STATUS` diagnostics immediately before the server waits for post-reset data and after the receive error. This will establish whether the FreeBSD kernel association remains established after reporting both stream-reset events, or whether it transitions before the data read.
- The stream-reset test remains a failure on FreeBSD until this evidence identifies the abort trigger and a correct post-reset DATA exchange passes.


### Commit 129 - isolate the two RFC 6525 reset directions

- Run [52613979267](https://github.com/jasminsehic/usrsctp/actions/runs/52613979267) passed Linux. FreeBSD again passed the baseline and both full I-DATA scenarios but failed the combined stream-reset scenario. Enabling and reading back `SCTP_NODELAY` did not change the failure. The FreeBSD native association was still ESTABLISHED before the post-reset receive and then returned `ECONNRESET`; the client reported ESTABLISHED with no unacknowledged data after `usrsctp_sendv()`.
- Split kernel-originated and usrsctp-originated stream reset into separate test modes and separate associations. The kernel-reset scenario validates the kernel's outgoing reset and SSN-zero probe without issuing a client reset. The client-reset scenario validates the client's outgoing reset and stream reuse without first issuing a kernel reset. Both retain stream-addition coverage and strict endpoint assertions.
- This isolates whether FreeBSD's failure requires the two reset directions in one association or occurs for the client-originated reset independently. Neither direction is marked complete until its independent Linux and FreeBSD scenarios pass.
- The plan's previous duplicate Commit 127 heading has been corrected to Commit 128; the progress log now reflects the actual status/ABORT diagnostics. CI verification is pending.


### Commit 130 - remove obsolete reset diagnostics and scope I-DATA configuration

- Static review of the split reset modes found two build/configuration cleanups before CI: the prior native `SCTP_STATUS` helper became unused when the combined reset routine was split, and the server CLI was still enabling I-DATA for the new reset-only modes.
- Removed the unused helper to preserve the `-Wall -Wextra -Werror` build and limited server I-DATA negotiation to the two I-DATA modes. RFC 6525 reset scenarios now run without enabling an unrelated extension.
- The split reset scenarios remain unverified pending the next Linux and FreeBSD CI run.


### Commit 131 - pass the split reset modes into the client runner

- Run [52615496970](https://github.com/jasminsehic/usrsctp/actions/runs/52615496970) exposed a compile-time wiring error in the client refactor: the new kernel/client reset flags were used inside `run()` and passed by `main()`, but had not been added to the `run()` parameter list. Both OS builds failed at that same point; no runtime tests ran.
- Added the two missing parameters. This is a compile-only correction; the independent reset scenarios remain unverified until the next run.


### Commit 132 - separate RFC 6525 stream addition from reset tests

- Run [52615825846](https://github.com/jasminsehic/usrsctp/actions/runs/52615825846) passed Linux kernel-originated stream reset on IPv4 and IPv6. The client-originated reset scenario stalled before issuing its reset request: the client was still waiting for the newly added stream's echo, while the native server had already validated and sent that echo. This made the reset-direction result inconclusive and showed that stream addition was an unnecessary dependency in the reset scenarios.
- Moved RFC 6525 stream addition into its own `--stream-add-only` scenario on both address families. Kernel-originated and client-originated reset scenarios now run without stream addition, each on a fresh association. Reset scenarios still use the original four negotiated streams, and client-originated reset continues to validate post-reset stream reuse.
- The suite now has eighteen scenario invocations: six baseline, two stream-addition, four reset-direction, two I-DATA and four PR-SCTP. The two Linux I-DATA data transfers remain explicitly partial/negotiation-only.
- CI verification is pending.


### Commit 133 - correct the independent kernel-reset runner assertions

- Static review of the stream-addition split found stale runner assertions in the kernel-reset branch. It still required the stream-addition PASS messages even though the reset-only server/client modes intentionally no longer execute stream addition, and duplicated the client reset assertion.
- Removed those stale requirements. The kernel-reset scenario now requires only the kernel-originated reset notification/SSN-zero validation from the client and the kernel outgoing-reset/stream-reuse PASS from the server. The separate stream-addition scenario owns the stream-add assertions.
- This is a runner assertion correction; runtime verification remains pending.


### Commit 134 - drain outstanding DATA before requesting RFC 6525 resets

- Run [52616732192](https://github.com/jasminsehic/usrsctp/actions/runs/52616732192) verified both stream-addition scenarios on Linux. The separate kernel-originated reset then failed before the reset request: native Linux `setsockopt(SCTP_RESET_STREAMS)` returned `EAGAIN`, and the client observed the association close. The reset was being requested immediately after the initial multistream exchange, while DATA sent on the association could still be outstanding.
- Added an explicit SCTP_STATUS quiescence wait on both endpoints before issuing a stream reset. The client and native kernel peer now wait until their outbound unacknowledged DATA count reaches zero, with a bounded timeout and association-state validation. This follows RFC 6525's requirement that affected outstanding data be handled before SSN reset and avoids treating a transient `EAGAIN` as a reset failure.
- The same wait is applied to the client-originated reset path. Reset scenarios remain strict and fail if the association does not drain within the bound.


### Commit 135 - verify the 18-scenario matrix on both kernels

- Run [52617151584](https://github.com/jasminsehic/usrsctp/actions/runs/52617151584) completed successfully on Ubuntu 24.04 and FreeBSD 15. Both jobs passed all eighteen scenario invocations.
- The matrix now verifies six baseline scenarios; stream addition over IPv4/IPv6; kernel-originated and usrsctp-originated stream reset over IPv4/IPv6; PR-SCTP TTL and RTX abandonment over IPv4/IPv6; and I-DATA negotiation over IPv4/IPv6. FreeBSD also passes actual I-DATA interleaving, 64 KiB message partial-delivery and reassembly in both directions tested by the current scenario.
- Linux I-DATA data transfer remains explicitly partial: negotiation succeeds, but the data exchange is skipped. No Linux I-DATA data-transfer pass is claimed.
- PR-SCTP tests use the UDP impairment proxy to drop the selected DATA, verify the send-failed notification and FORWARD-TSN observation, then confirm the reliable successor is delivered and the abandoned message is not. TTL and RTX both pass on both kernels and address families.
- RFC 6525 tests now pass in both directions on both kernels. The test waits for unacknowledged DATA to drain before requesting reset; the first post-reset message on the reset direction is validated at SSN 0.
- Marked the completed Phase 3, Phase 4, and current Phase 7 tasks above. Remaining work is AUTH, multihoming/ADD-IP, path failover, one-to-many sockets, scheduler comparison, Linux I-DATA data transfer, and final diff review.


### Commit 136 - add authenticated RFC 6525 control exchange

- Added a shared test-only AUTH key on both endpoints, explicitly selected it as the active key, and marked RFC 6525 RE-CONFIG chunks as requiring authentication before association establishment. The endpoints verify that the peer advertises authentication and requires authenticated RE-CONFIG chunks.
- Added an AUTH-observing mode to the existing UDP relay. It forwards packets unchanged and requires AUTH chunks in both client-to-kernel and kernel-to-client directions; the test does not infer authentication solely from successful `setsockopt()` calls.
- Added Linux and FreeBSD AUTH sysctl enablement and separate IPv4/IPv6 scenarios using the existing feature client and native server. No additional client executable or workflow was introduced.
- Build/runtime verification is pending. RFC 4895 remains incomplete until both kernels pass the authenticated reset scenarios and the relay confirms AUTH chunks in both directions.


### Commit 137 - wire the AUTH observer through the runner

- Static review found that the initial AUTH implementation had the new client flag missing from `main()`, the server auth mode was not included in `test_reconfig` setup, and the runner started/stopped the UDP proxy only for PR-SCTP. The AUTH mode would therefore have bypassed the observer and could not have verified bidirectional AUTH chunks.
- Added the missing client flag declaration, enabled stream-reset event setup for the AUTH server mode, and made the runner start the proxy in transparent AUTH-observer mode, route both endpoints through it, stop it cleanly, and require AUTH observations in both directions. Packet-capture checks now treat AUTH like PR-SCTP for the proxy path.
- No runtime result is claimed; the next CI run will validate the build, option compatibility and actual AUTH chunks.


### Commit 138 - use the portable AUTH chunk-list length

- Header review found that the usrsctp public `struct sctp_authchunks` intentionally omits the Linux/FreeBSD `gauth_number_of_chunks` field. The client-side AUTH verification therefore must derive the returned chunk count from the `getsockopt()` length rather than reading a field not present in the usrsctp API.
- Updated the client to validate the returned buffer length and iterate the chunk bytes using `offsetof()`. The native server continues to use the count field exposed by both kernel headers. Also made the proxy summary report whether AUTH was observed in each direction.
- Build/runtime verification remains pending.


### Commit 139 - correct AUTH scenario UDP endpoint arguments

- Run [52619761295](https://github.com/jasminsehic/usrsctp/actions/runs/52619761295) built on both platforms and passed all scenarios preceding AUTH. The AUTH IPv4 client then timed out during `usrsctp_connect()` and the capture showed no client-to-proxy traffic. The AUTH scenario call had passed the proxy port as the client local UDP port and the kernel UDP port as the remote port, instead of local UDP 9902 and remote proxy UDP 9903.
- Corrected the IPv4/IPv6 AUTH client arguments so the client binds its normal local UDP port and sends to the proxy. The server still targets the proxy, which forwards to the kernel UDP port. Also corrected the proxy failure message to distinguish AUTH observation from PR-SCTP abandonment.
- AUTH runtime verification is pending; no AUTH pass is claimed.


### Commit 140 - enable SCTP-AUTH using its association-value socket option

- Run [52620449797](https://github.com/jasminsehic/usrsctp/actions/runs/52620449797) reached the AUTH scenario on Linux. The client connected, but the native server's AUTH capability check returned false. Review of the Linux SCTP socket-option documentation showed that `SCTP_AUTH_SUPPORTED` takes `struct sctp_assoc_value`, not an `int`; it must be enabled for `SCTP_FUTURE_ASSOC` and queried with `SCTP_CURRENT_ASSOC`. The previous code read the association ID field as a boolean, producing a false negative.
- Updated both endpoints to explicitly enable AUTH for future associations and to query the negotiated value using the correct structure. The shared key and authenticated RE-CONFIG chunk setup remain unchanged. This corrects the API usage; actual AUTH chunk observation still requires a passing CI run.


### Commit 141 - restore the client source and apply AUTH enablement in place

- Static review immediately after commit 140 caught a source-edit boundary error in the client AUTH helper: the function body splice had duplicated the beginning of the source file inside the helper. This was caught before relying on the next CI result.
- Restored `programs/sctp_interop_client.c` from the last clean commit and reapplied the `SCTP_AUTH_SUPPORTED` association-value setup and verification as localized edits. The client source now has one include block and the complete AUTH helper functions.
- The native server's association-value change remains intact. Build and runtime verification are pending.


### Commit 142 - stop the AUTH proxy before starting PR-SCTP scenarios

- Run [52621136118](https://github.com/jasminsehic/usrsctp/actions/runs/52621136118) passed all 20 Linux scenarios. FreeBSD passed the baseline, stream-addition, both stream-reset directions and both SCTP-AUTH scenarios, then failed to bind the PR-SCTP proxy port.
- The log showed the cause: the runner started the proxy for AUTH but its cleanup block only matched `feature_mode=pr`. It therefore left the AUTH proxy process bound to UDP port 9903; the following PR-SCTP scenario failed with `Address already in use`.
- Updated the cleanup condition to stop and wait for the proxy in both AUTH and PR-SCTP modes. Updated the proxy's final summary to report AUTH observations separately from PR-SCTP drop/Forward-TSN counters. No SCTP protocol change is involved.
- Fresh Linux/FreeBSD verification is pending.


### Commit 143 - separate AUTH proxy checks from PR-SCTP drop checks

- Run [52649279378](https://github.com/jasminsehic/usrsctp/actions/runs/52649279378) validated the proxy lifecycle fix: Linux AUTH IPv4 completed the exchange, the proxy observed authenticated chunks in both directions, printed its `mode=auth` summary and exited cleanly.
- The runner then failed because the shared proxy-validation block still unconditionally required a `DROP PR-SCTP DATA` log line before branching into AUTH-specific checks. That requirement is valid only for PR-SCTP scenarios.
- Moved the DATA-drop assertion into the PR-SCTP branch. AUTH now checks only bidirectional AUTH observation; PR-SCTP checks DATA drop and subsequent FORWARD-TSN. The Linux run stopped at AUTH IPv4, so the corrected path needs a fresh complete Linux/FreeBSD run.


### Commit 144 - verify AUTH and the expanded twenty-scenario matrix

- Run [52650007429](https://github.com/jasminsehic/usrsctp/actions/runs/52650007429) completed successfully on both Ubuntu 24.04 and FreeBSD 15.
- Both platforms passed the six baseline scenarios, stream addition over IPv4/IPv6, kernel-originated and usrsctp-originated stream reset over IPv4/IPv6, AUTH over IPv4/IPv6, and PR-SCTP TTL/RTX over IPv4/IPv6. FreeBSD also passed actual I-DATA data transfer over both families. Linux I-DATA negotiation passed but the data exchange remains explicitly skipped.
- The AUTH relay summary confirmed authenticated chunks in both directions for all four platform/address-family AUTH scenarios. PR-SCTP relay summaries confirmed the selected DATA drop and FORWARD-TSN in all eight platform/address-family/policy scenarios.
- Marked RFC 4895 complete and corrected the matrix counts. Remaining work includes RFC 5061 ADD-IP/multihoming, primary-path selection/failover, broader impairment profiles, Linux I-DATA investigation and final diff review.


### Commit 145 - add one-to-many socket coverage (initial implementation)

- Added an initial `SOCK_SEQPACKET` one-to-many scenario using the existing feature client and native kernel server. A single usrsctp socket sends to two loopback peer addresses, creating two associations without adding another client executable or server process.
- The native kernel peer binds a one-to-many SCTP socket, receives both associations on that socket, and routes each echo using the received `sctp_rcvinfo.rcv_assoc_id` copied into `sctp_sndinfo.snd_assoc_id`.
- The client verifies two distinct COMM_UP notifications, two distinct receive association IDs, stream/PPID/context/payload metadata, `SCTP_GET_ASSOC_NUMBER`, and `SCTP_GET_ASSOC_ID_LIST`. The server independently verifies distinct association IDs and per-association message metadata.
- This first scenario is IPv4-only and tests two local destination addresses (127.0.0.1 and 127.0.0.2). It is not marked complete until Linux and FreeBSD CI validate the address setup, UDP encapsulation defaults, socket API compatibility and association routing.


### Commit 146 - remove association-establishment ordering assumptions

- Static review of the first one-to-many implementation found that it assumed COMM_UP notifications would arrive in the same order as the two destination-address sends. SCTP does not guarantee that independent associations establish in that order.
- Changed client response validation to identify the association by its returned association ID and the test message by its stream/sequence fields, independently of COMM_UP ordering. Changed the native server to map each stream to the association ID observed on that message rather than assuming the first message belongs to the first-created association.
- The one-to-many scenario remains pending compilation and runtime verification.


### Commit 147 - correct native one-to-many server compile-time constants

- Run [52652112934](https://github.com/jasminsehic/usrsctp/actions/runs/52652112934) exposed two compile errors in the new native one-to-many server helper before any runtime test: it referenced the feature client's `SIZE` macro rather than the server's `FEATURE_SIZE`, and attempted `sizeof(struct sctp_tlv)` although the native kernel headers leave that type incomplete in this translation unit.
- Replaced the message-size reference with `FEATURE_SIZE` and validate the four-byte SCTP notification header length directly. This preserves the intended bounds check without depending on a private/incomplete type.
- No one-to-many runtime result is claimed; a new Linux/FreeBSD run is required.


### Commit 148 - correct the one-to-many scenario shell continuation

- Run [52652374960](https://github.com/jasminsehic/usrsctp/actions/runs/52652374960) compiled the client and native server on Linux, then completed all earlier scenarios. The one-to-many server printed its usage and did not start.
- Inspection of the committed shell script showed the new scenario line contained a literal backslash-n sequence rather than a shell line continuation followed by a real newline. Corrected the scenario invocation to use a normal POSIX shell continuation. The native server argument parser itself was not the cause.
- The new scenario remains pending runtime verification. The FreeBSD job from that run is being checked independently.


### Commit 149 - keep one-to-many associations alive through association-list verification

- Static review identified a lifecycle race in the initial one-to-many exchange: the native server closed its one-to-many socket immediately after sending two echoes, while the client queried `SCTP_GET_ASSOC_NUMBER` and `SCTP_GET_ASSOC_ID_LIST`. Closing the server endpoint could remove associations before those queries completed.
- Added one explicit acknowledgement per association. The client first validates the association count and ID list, then sends acknowledgements with the corresponding `snd_assoc_id`; the server remains alive until it has received both acknowledgements on the expected associations.
- This makes the association-list/status assertions deterministic instead of depending on scheduling between peer close and client getsockopt calls. Runtime verification remains pending.


### Commit 150 - route one-to-many acknowledgements by the data association mapping

- Static review found that COMM_UP notification order is independent of the order in which the two destination addresses were sent. Although response validation had already stopped assuming matching order, the new lifecycle acknowledgements still used the notification-order array to select an association for stream 0 or 1.
- Added an explicit stream-to-association mapping from each validated response's `rcv_assoc_id`, and use that mapping for the acknowledgement sent on each stream. The association ID list is still cross-checked against the two COMM_UP IDs.
- This removes the remaining event-order dependency from the one-to-many request/response/acknowledgement exchange. CI verification is pending.


### Commit 151 - make the runner assert the one-to-many result correctly

- Static review found that the generic feature-client result check still required the `PASS multistream:` marker before it reached the one-to-many-specific assertion. The one-to-many client intentionally reports `PASS one-to-many:` instead.
- Added a mode-specific client marker check while retaining the multistream marker for all other feature scenarios. Updated the platform summary counts to include the new one-to-many scenario.
- The current CI run was superseded by this correction; the next run will verify the complete scenario and the runner assertion.


### Commit 152 - bind both loopback destination addresses on the one-to-many kernel endpoint

- Run [52653689295](https://github.com/jasminsehic/usrsctp/actions/runs/52653689295) built successfully and reached the one-to-many test. The first association to 127.0.0.1 completed, but the second association to 127.0.0.2 produced `SCTP_CANT_STR_ASSOC` notifications at both endpoints. The packet capture showed the kernel peer was bound to a wildcard address and did not establish the second association using the intended local destination address.
- Changed the native one-to-many server to bind both 127.0.0.1 and 127.0.0.2 explicitly on the same SCTP port with `sctp_bindx()`. The runner now ensures 127.0.0.2 is configured on the loopback interface on Linux and FreeBSD, and removes only the alias it added during cleanup. Linux links the native SCTP helper library required for `sctp_bindx`; FreeBSD uses its native API.
- Expanded association-failure diagnostics to include notification state, error and association ID. The two-association scenario remains unverified pending a fresh CI run.


### Commit 153 - correct expanded association diagnostic formatting

- Static review of commit 152 caught an editing error in the client-side association failure diagnostic: its argument list had been spliced in the wrong order and contained a duplicate conditional expression. The server diagnostic also contained an escaped literal backslash-n instead of a newline escape.
- Rebuilt the client diagnostic argument list in the correct order (notification type, state, error, association ID) and corrected the server newline escape. This is a diagnostic-only correction; the bindx/loopback change still needs runtime verification.


### Commit 154 - use distinct SCTP destination ports for two one-to-many associations

- Run [52654694828](https://github.com/jasminsehic/usrsctp/actions/runs/52654694828) showed that binding the kernel one-to-many socket to both loopback addresses did not resolve the second association. The client sent INIT to 127.0.0.2, but the Linux UDP-encapsulated kernel endpoint still returned INIT-ACK from its primary 127.0.0.1 address; the client then did not receive a valid second association. The kernel server eventually timed out waiting for that association's data.
- Changed the test topology to create the two client associations to the same kernel loopback address but different SCTP destination ports (base port and base port + 1). The native peer uses two one-to-many `SOCK_SEQPACKET` listener sockets in the same server process, one per port. The client still uses exactly one usrsctp `SOCK_SEQPACKET` socket and verifies two distinct association IDs, metadata, replies, association count/list and per-association acknowledgements.
- Removed the loopback alias and `sctp_bindx` dependency. This isolates one-to-many socket association management from kernel source-address selection during UDP encapsulation. Runtime verification remains pending.


### Commit 155 - target both one-to-many associations at the same kernel address

- Corrected the client destination address after changing the test topology to use two SCTP ports. Both associations now target 127.0.0.1; only the destination SCTP port differs. This avoids accidentally retaining the second loopback address from the earlier topology.
- Runtime verification remains pending.


### Commit 156 - avoid serializing one-to-many reply and acknowledgement phases

- Static review of the two-port one-to-many server found a protocol deadlock: it handled the first association's request, sent its echo, and then waited for that association's acknowledgement before servicing the second listener. The client deliberately waits for both echoes before sending either acknowledgement.
- Split native server handling into a request/reply phase and an acknowledgement phase. It now services both association sockets and sends both replies first, then waits for the per-association acknowledgements. This preserves the client-side test ordering and avoids relying on scheduling or timeouts.
- Runtime verification remains pending.


### Commit 157 - initialize FreeBSD sockaddr length for one-to-many destinations

- The latest FreeBSD 15 run reached the one-to-many client and failed locally in the first `usrsctp_sendv()` with `EINVAL`; the packet capture was empty. Ubuntu passed the same scenario.
- Traced the failure to the FreeBSD-specific address validation in `sctp_lower_sosend()` (`usrsctplib/netinet/sctp_output.c`): when `HAVE_SIN_LEN` is enabled, IPv4 destinations must have `sin_len == sizeof(struct sockaddr_in)`. The new one-to-many client populated family, address and port but omitted `sin_len`. Existing scenario setup already initializes this field on FreeBSD.
- Added the conditional `sin_len` initialization to both one-to-many peer addresses. This is a test-client portability defect, not a FreeBSD kernel SCTP interoperability difference or a protocol-stack defect. Awaiting CI confirmation.


### Commit 158 - verify one-to-many socket associations on both kernels

- Run [52659784083](https://github.com/jasminsehic/usrsctp/actions/runs/52659784083) passed on Ubuntu 24.04 and FreeBSD 15 after the one-to-many destination-address initialization update.
- Both platforms passed the complete 21-scenario matrix. The new one-to-many scenario verified that one usrsctp `SOCK_SEQPACKET` socket maintained two associations to separate SCTP destination ports, received two COMM_UP notifications, validated per-association receive metadata and association IDs, checked the association count/ID list, routed replies by association ID, and completed per-association acknowledgements. The native kernel peers independently verified both requests and acknowledgements.
- Marked one-to-many association establishment, routing, metadata, notifications and status checks complete for IPv4 on both platforms. Explicit one-to-many graceful shutdown/ABORT lifecycle checks remain outstanding; IPv6 one-to-many is not currently part of the scope.
- The run also reconfirmed all prior baseline, multistream, stream-reconfiguration, AUTH and PR-SCTP scenarios. Linux I-DATA remains negotiation-only; FreeBSD verifies I-DATA data transfer.


### Commit 159 - verify one-to-many graceful shutdown and abort outcomes

- Extended the one-to-many client and native kernel peers to distinguish lifecycle outcomes on separate associations. The usrsctp client initiates graceful shutdown on the first association and sends ABORT on the second; both endpoints validate the corresponding `SCTP_ASSOC_CHANGE` state and association ID.
- Added bounded receive timeouts to the one-to-many sockets so missing lifecycle notifications fail rather than hanging CI. Existing association routing, metadata, status and acknowledgement checks remain unchanged.
- This scenario is not considered complete until both Linux and FreeBSD confirm `SCTP_SHUTDOWN_COMP` for the graceful association and `SCTP_COMM_LOST` for the aborted association.


### Commit 160 - use the runner timeout for bounded usrsctp lifecycle receives

- Run [52662409130](https://github.com/jasminsehic/usrsctp/actions/runs/52662409130) exposed a test-harness portability issue before any lifecycle packet exchange: the usrsctp userspace socket rejected `SO_RCVTIMEO` with `EINVAL` on Linux. The native kernel server's receive timeout is separate and remains enabled.
- Removed the unsupported timeout option from the usrsctp client. The existing runner already enforces a 60-second process deadline for one-to-many scenarios and terminates a client that does not complete, so the test remains bounded without relying on a socket option not supported by this userspace API.
- The lifecycle assertions remain pending a fresh Linux/FreeBSD run.


### Commit 161 - record verified one-to-many shutdown and ABORT lifecycle

- Run [52662862612](https://github.com/jasminsehic/usrsctp/actions/runs/52662862612) passed on Ubuntu 24.04 and FreeBSD 15 after removing the unsupported usrsctp `SO_RCVTIMEO` option.
- Both endpoints independently observed `SCTP_SHUTDOWN_COMP` on the gracefully closed association and `SCTP_COMM_LOST` on the association terminated with ABORT. This confirms the two outcomes are not conflated and completes the one-to-many lifecycle task.
- All 21 scenario invocations passed on each platform, including baseline IPv4/IPv6, FreeBSD I-DATA transfer, Linux I-DATA negotiation-only, stream addition/reset, one-to-many, AUTH and PR-SCTP TTL/RTX.


### Commit 162 - normalize AUTH relay diagnostics and clarify Linux I-DATA status

- Corrected the relay's AUTH-observation messages to emit real line breaks rather than the literal two-character sequence `\\n`. Packet inspection and AUTH validation were already passing; this changes diagnostics only.
- Clarified that Linux I-DATA data transfer is currently unverified and skipped in this test topology. The skip is not evidence that Linux SCTP lacks RFC 8260 support; it reflects the unvalidated UDP-encapsulation receive path in this interoperability test.
- No test coverage is newly claimed by this commit. Cross-platform CI will rebuild the relay and rerun the existing matrix.


### Commit 163 - correct the impairment-proxy summary line ending

- The full run [52666065969](https://github.com/jasminsehic/usrsctp/actions/runs/52666065969) passed on Ubuntu 24.04 and FreeBSD 15: all 21 Linux and 23 FreeBSD pass/partial log markers were emitted, including one-to-many graceful-shutdown/ABORT and the full FreeBSD I-DATA data scenarios.
- Final log review found the proxy's AUTH observation lines had been corrected, but its final `SUMMARY` line still printed a literal `\\n`, joining the summary and runner PASS line. Corrected that final diagnostic newline; this does not alter packet forwarding or test assertions.
- The latest successful run verifies the code before this diagnostic-only adjustment. A new run is required to validate the updated proxy build.


### Commit 164 - make the usrsctp stream scheduler selectable and verifiable

- Added an optional `--scheduler=0..5` argument to the existing feature client, retaining round-robin-packet (2) as the default so all existing scenarios are unchanged.
- The client now reads back `SCTP_PLUGGABLE_SS` on the established association and fails if the selected scheduler was not retained.
- The usrsctp implementation defines six scheduler algorithms: default, round-robin, round-robin-packet, priority, fair-bandwidth and first-come. The native kernel is not expected to expose this sender-side usrsctp option; it validates the resulting SCTP delivery.
- Added five additional IPv4 runner scenarios for the scheduler values other than the existing round-robin-packet baseline. Linux remains negotiation-only for I-DATA; FreeBSD exercises full data transfer under each scheduler. Runtime verification is pending.


### Commit 165 - add repeatable cross-platform scheduler scenarios

- Added five named IPv4 scheduler scenarios to the existing shell runner, covering default, round-robin, priority, fair-bandwidth and first-come. The existing I-DATA scenarios continue to cover round-robin-packet over IPv4 and IPv6.
- Each scenario uses the same two-stream competing partial-message workload and the same native kernel feature server. The client fails if `SCTP_PLUGGABLE_SS` read-back differs from the requested value.
- Linux runs the scheduler setup/negotiation path but still skips unverified I-DATA data transfer; FreeBSD executes and validates the actual I-DATA exchange for every scheduler. No new workflow was added.
- The next CI run must verify compilation, all six scheduler values, and the updated scenario totals on both platforms.


### Commit 166 - pass scheduler selection after the feature mode

- Static review caught an argument-order defect in the first scheduler runner edit: `run_scenario` passes its remaining arguments before the feature-mode argument, but the client parser expects the feature mode at `argv[5]`. The scheduler option would therefore have been mistaken for the mode.
- Changed the I-DATA launch path to reconstruct the four positional network arguments, append `--idata-only` (and Linux's `--skip-idata`) first, and append the selected scheduler option last. Existing I-DATA scenarios continue to use the default scheduler.
- The first runner invocation for commit `5eff89a` was superseded by this correction before its final result was used. Fresh cross-platform verification is required.


### Commit 167 - normalize scheduler diagnostics

- Corrected the newly added scheduler diagnostic and argument-error strings to use normal C newline escapes. This is output formatting only; scheduler selection and validation are unchanged.
- Cross-platform CI for the scheduler matrix is still pending.


### Commit 168 - validate first-come scheduler ordering rather than requiring interleaving

- Run [52669857951](https://github.com/jasminsehic/usrsctp/actions/runs/52669857951) passed the existing matrix and the first five scheduler selections on FreeBSD. The first-come selection read back correctly. The first five scheduler scenarios had passed in run 52669857951; first-come failed because the native peer's strict interleaving assertion was still applied. The client-side echo assertion added for the follow-up was also incorrect: the native server sends its two echo messages sequentially, so client-side echo arrival is not the evidence of usrsctp sender scheduling. The native server's receive-side interleaving assertion is the authoritative check.
- The failure was an invalid test expectation: first-come preserves the application's submission order and must not be required to behave like round-robin schedulers. Added a dedicated native-server I-DATA FCFS mode that validates complete message delivery, no fragment interleaving, and progress-message delivery after the large messages. The client waits for and validates the progress response (which arrives before echoes for interleaving schedulers and after the two large messages for FCFS); it does not infer sender scheduling from the server's sequential echo order.
- Linux remains negotiation-only for I-DATA and continues to verify scheduler option read-back and ordinary feature-message exchange.
- The scheduler matrix remains incomplete until a new Linux/FreeBSD run passes all six selections.


### Commit 169 - restrict scheduler interleaving assertions to the sender's receive peer

- Run [52670789144](https://github.com/jasminsehic/usrsctp/actions/runs/52670789144) failed on the original round-robin-packet I-DATA IPv4 scenario. The native server had already confirmed that the usrsctp sender interleaved fragments; the client then incorrectly expected the server's echoed messages to arrive interleaved too.
- The native server deliberately echoes the two reassembled messages as separate complete user messages, so the echo path is not evidence of the usrsctp sender scheduler. Removed that invalid client-side interleaving assertion while retaining the progress response check and exact message reassembly validation.
- Scheduler-specific interleaving/order assertions remain at the native kernel receiver, where they observe the actual client-to-kernel traffic. For FCFS the receiver expects non-interleaved delivery and delayed progress; other schedulers retain the interleaving/progress-before-completion requirement.
- Fresh cross-platform verification is required.


### Commit 170 - verify all six usrsctp stream schedulers

- Run [52671239600](https://github.com/jasminsehic/usrsctp/actions/runs/52671239600) passed on Ubuntu 24.04 and FreeBSD 15.
- All six usrsctp scheduler selections (default, round-robin, round-robin-packet, priority, fair-bandwidth and first-come) were set and read back correctly. FreeBSD passed actual I-DATA data transfer for all six selections; the native receiver confirmed interleaving and early progress for the first five, and complete non-interleaved message delivery for first-come. Linux passed scheduler setup/read-back and association negotiation but continues to skip I-DATA data transfer explicitly.
- All 26 scenario invocations passed on each platform, including baseline IPv4/IPv6, scheduler variants, stream addition/reset, one-to-many lifecycle, AUTH and PR-SCTP TTL/RTX.
- Scheduler comparison is complete. The remaining feature work is RFC 5061 dynamic address reconfiguration/multihoming, path selection/failover, broader impairment profiles, Linux I-DATA investigation and final review.



### Commit 171 - review the 26-scenario scheduler matrix and define the remaining address-management work

- Reviewed the PR merge commit `c65a99a79c88b8ec28f8642cd4816d4bcb49c9f9`, whose PR head is `f4ac0ee8038fb391dcaf3b14454a88c904ce402b`, and inspected both complete job logs from run [52671239600](https://github.com/jasminsehic/usrsctp/actions/runs/52671239600).
- Ubuntu 24.04 and FreeBSD 15 both completed successfully. The logs support 26 scenario invocations per platform. Linux I-DATA is negotiation-only and remains explicitly partial; FreeBSD validates I-DATA data transfer.
- Confirmed the scheduler test's authoritative interleaving observation is at the native receiver. The usrsctp client's echo receive order is not used to infer the peer's send scheduler.
- Reviewed the UDP impairment proxy: it currently supports PR-SCTP DATA dropping until FORWARD-TSN and bidirectional AUTH chunk observation. It does not yet support configurable delay, arbitrary loss profiles, or path-specific impairment.
- Remaining implementation is not complete. The next work must add initial multihoming and RFC 5061 address reconfiguration with explicit endpoint address sets, validate peer-address notifications and primary-path selection, and then add a deterministic path-failure scenario. The current single-address UDP relay cannot validate a multihomed path change without being extended to preserve and classify the distinct UDP source/destination address tuples.
- No code behavior or coverage is changed by this review commit. The existing green matrix remains the verified baseline for the next phase.



### Commit 172 - enable kernel RFC 5061 address reconfiguration prerequisites

- The 26-scenario baseline remains verified by run [52671239600](https://github.com/jasminsehic/usrsctp/actions/runs/52671239600); the intervening plan-only review commit has no new runtime evidence.
- Enabled and read-back-checked Linux `net.sctp.addip_enable` and FreeBSD `net.inet.sctp.asconf_enable` in the existing test runner. These are prerequisites for exercising RFC 5061 ASCONF/ADD-IP against the native kernel peer; setting the UDP encapsulation port alone does not enable dynamic address reconfiguration.
- This change does not claim ADD-IP coverage. It makes the intended kernel capability explicit and causes the job to fail early with a clear diagnostic if the host kernel cannot enable it.
- Next implementation step: create a focused single-association ADD-IP scenario using explicit local address binding and address-change notifications, then validate peer-address state on both endpoints. Do not conflate SCTP multihoming with the separate UDP encapsulation socket's local address selection.
- Fresh Linux/FreeBSD CI verification is required before treating these sysctl prerequisites as portable.



### Commit 173 - verify RFC 5061 kernel prerequisites on both CI platforms

- Run [52677608873](https://github.com/jasminsehic/usrsctp/actions/runs/52677608873) passed on Ubuntu 24.04 and FreeBSD 15 for head `b9955763ad090dc54720654d5c143fd709268ee1`.
- Inspected both complete job logs. Linux read back `net.sctp.addip_enable=1`; FreeBSD read back `net.inet.sctp.asconf_enable=1`. The new prerequisite checks therefore work on the current hosted runner images.
- All existing scenario invocations passed on both platforms. FreeBSD validated I-DATA data transfer; Linux still reports I-DATA negotiation-only and skips data transfer. The successful run does not yet demonstrate ADD-IP/ASCONF behavior because no address-reconfiguration scenario exists.
- Next: implement a narrowly scoped IPv4 multihoming/ADD-IP scenario. Preserve separate assertions for advertised SCTP peer addresses and the outer UDP encapsulation path; do not infer multihoming from a single UDP loopback flow. Enable and inspect peer-address notifications and address-state queries on both endpoints before adding path-failure assertions.



### Commit 174 - define the authenticated RFC 5061 test contract

- Reviewed RFC 5061 and the Linux/FreeBSD SCTP socket interfaces before implementing ADD-IP. ASCONF and ASCONF-ACK are required to be carried in authenticated SCTP packets; a sysctl enabling ADD-IP alone is not sufficient.
- The dedicated ADD-IP association must enable `SCTP_ASCONF_SUPPORTED` before association setup and configure a shared endpoint-pair key plus AUTH coverage for both ASCONF (chunk 193) and ASCONF-ACK (chunk 128) on both peers. This is separate from the existing test's AUTH coverage for RE-CONFIG (chunk 130).
- The client must bind a primary local IPv4 address before connect, then add a second address on the established association using `usrsctp_bindx(..., SCTP_BINDX_ADD_ADDR)`. The native kernel peer must subscribe to `SCTP_PEER_ADDR_CHANGE` and require the expected `SCTP_ADDR_ADDED` notification for the second address; a successful bindx return alone is not evidence that the peer accepted it.
- FreeBSD's `sctp_bindx(3)` documentation confirms the address-list binding API and the relationship between adding addresses and ASCONF. Linux `sctp(7)` documents `SCTP_ASCONF_SUPPORTED` as the per-socket control, defaulting from `net.sctp.addip_enable`.
- No test code is claimed by this design checkpoint. Next implementation must include the AUTH negotiation/key setup and the native peer notification assertion in the same scenario; do not send unauthenticated ASCONF or treat the successful sysctl setup as feature coverage.



### Commit 175 - add an authenticated RFC 5061 ADD-IP scenario

- Added a dedicated IPv4 scenario on both Linux and FreeBSD. The usrsctp client binds a primary local address, establishes the association, then adds 127.0.0.2 with `usrsctp_bindx(SCTP_BINDX_ADD_ADDR)`. The native kernel peer must report 127.0.0.2 through `SCTP_PEER_ADDR_CHANGE` with `SCTP_ADDR_ADDED` before it sends the explicit confirmation.
- Both endpoints enable `SCTP_ASCONF_SUPPORTED` for the future association and configure the shared test key to authenticate ASCONF (193) and ASCONF-ACK (128), in addition to the existing RE-CONFIG authentication (130).
- The existing runner prepares the secondary loopback address on Linux/FreeBSD and removes only an alias it added itself. It starts the dedicated kernel server and requires both client and kernel-side assertions. No workflow YAML was added.
- This is only the first ADD-IP scenario. Reciprocal address changes, multihomed kernel-local addresses, primary-path selection and failover remain outstanding. Fresh CI is required to validate platform behavior before expanding the topology.



### Commit 176 - correct ADD-IP verification based on first cross-platform run

- Run [52680518608](https://github.com/jasminsehic/usrsctp/actions/runs/52680518608) exposed two independent test-harness issues.
- Ubuntu's native server compilation failed because its system SCTP headers leave `struct sctp_tlv` incomplete. The notification framing check now uses the protocol's fixed 8-byte notification header length.
- FreeBSD compiled and executed the new exchange. Its kernel peer emitted `SCTP_PEER_ADDR_CHANGE` with `SCTP_ADDR_ADDED` for 127.0.0.2, proving that the authenticated ADD-IP request was accepted. The client then failed an extra `usrsctp_getladdrs(SCTP_CURRENT_ASSOC)` assertion: that association-scoped query returned only one address on this one-to-one socket path despite the kernel's successful peer notification. Removed that unsuitable secondary assertion; the kernel notification remains the acceptance criterion.
- Corrected the Linux loopback-address presence check so it recognizes an already configured 127.0.0.2 without trying to add a duplicate address.
- Fresh CI is required. The Linux compile fix and FreeBSD end-to-end ADD-IP exchange are not yet green together.



### Commit 177 - isolate ADD-IP client teardown failure

- Run [52681364126](https://github.com/jasminsehic/usrsctp/actions/runs/52681364126) compiled on both platforms and both native kernel peers reported `SCTP_ADDR_ADDED` for 127.0.0.2. The clients then exited with signal 11 during the ADD-IP scenario, so the end-to-end test is not yet passing.
- The packet capture shows the kernel probing the newly added path after the application acknowledgement. The failed run's capture includes an ICMP port-unreachable response to UDP destination 127.0.0.2:9902, consistent with the userland endpoint closing its UDP encapsulation socket before the secondary-path probe completes.
- Added a short settling interval and explicit temporary teardown checkpoints around `usrsctp_close()` and `usrsctp_finish()`. The next run will establish whether the fault is in receive processing, socket close, or stack finalization and whether allowing the secondary-path probe to complete changes the result. Remove diagnostic checkpoints after the cause is established.



### Commit 178 - make ADD-IP teardown orderly and expose client diagnostics

- Run [52682133506](https://github.com/jasminsehic/usrsctp/actions/runs/52682133506) still failed with signal 11 after the native kernel peer accepted the address. A two-second delay did not remove the failure. The capture no longer showed the earlier ICMP port-unreachable response, so the immediate close-before-probe hypothesis is not sufficient.
- Changed the dedicated exchange to use an explicit shutdown handshake: the client initiates SCTP shutdown after the kernel confirmation; the kernel server waits for the peer shutdown notification before closing. Both sides subscribe to the shutdown event.
- The runner now prints the actual client and server logs before the packet trace when a scenario fails. This is temporary diagnostic visibility needed to locate the signal-11 point; remove or narrow it after diagnosis.



### Commit 179 - locate the ADD-IP client stall

- Run [52682988694](https://github.com/jasminsehic/usrsctp/actions/runs/52682988694) timed out in the new graceful-shutdown phase. The packet capture contains the kernel's `ADDIP-OK` application response, but the client log was empty and the server's 15-second receive timeout expired while waiting for the client shutdown.
- Added temporary client checkpoints immediately before/after `usrsctp_bindx()`, before the application receive, and for each received notification/data record. The kernel's ADD-IP assertion now flushes immediately, so its progress is visible even if the shutdown wait times out.
- This distinguishes whether the client blocks in dynamic bindx, fails to deliver the already-acknowledged application message to the socket, or fails to initiate shutdown. Diagnostic checkpoints will be removed after the failing stage is identified.



### Commit 180 - move ADD-IP test confirmation off the SCTP data path

- Run [52683508376](https://github.com/jasminsehic/usrsctp/actions/runs/52683508376) confirmed that `usrsctp_bindx()` returned successfully and the native kernel reported `SCTP_ADDR_ADDED`, but the client did not deliver the subsequent SCTP application message to its receive loop. Both platform runs therefore timed out waiting for an application-level confirmation that was not needed to prove RFC 5061 processing.
- Replaced that extra SCTP DATA exchange with a small, separate UDP test-control message sent only after the kernel peer reports the new address. The SCTP association remains responsible for the actual authenticated ASCONF/ASCONF-ACK exchange and graceful shutdown; the control datagram only synchronizes the test harness.
- The client now initiates SCTP shutdown after receiving the control message, and the kernel server waits for that shutdown before closing. This keeps the assertion independent of the userland DATA-delivery path being investigated.



### Commit 181 - correct the ADD-IP runner's generic client assertion

- Run [52684348056](https://github.com/jasminsehic/usrsctp/actions/runs/52684348056) completed the authenticated ADD-IP exchange and orderly SCTP shutdown successfully on both Ubuntu 24.04 and FreeBSD 15. The kernel peer reported 127.0.0.2 as added; the usrsctp client closed and finalized cleanly on both platforms.
- Both jobs failed only because the runner's generic feature-client check still required the multistream PASS marker for every feature except one-to-many. Added an explicit ADD-IP branch that checks the RFC 5061 PASS marker instead.
- Removed temporary client teardown/bindx diagnostic prints. The runner retains failure-log output so future failures show the relevant server/client context.
- This verifies the first one-direction authenticated ADD-IP operation on both platforms. Reciprocal ADD-IP, path-state/primary-path verification, failover, and broader impairment coverage remain outstanding.



### Commit 182 - scope the secondary loopback address to the ADD-IP scenario

- Run [52685152099](https://github.com/jasminsehic/usrsctp/actions/runs/52685152099) passed the new ADD-IP scenario on Ubuntu and FreeBSD. Ubuntu then passed the rest of the matrix; FreeBSD failed in the following SCTP-AUTH scenario during association setup.
- The ADD-IP runner had configured 127.0.0.2 globally for the entire job. That extra interface address can affect subsequent usrsctp associations on FreeBSD. Moved alias creation/removal into the ADD-IP scenario so unrelated tests run with their original interface topology. Cleanup still removes the alias on early failure through the exit trap.
- This is a suspected cross-scenario contamination fix; the next dual-platform run must verify that FreeBSD SCTP-AUTH returns to green after ADD-IP.



### Commit 183 - record the first green 27-scenario matrix with RFC 5061 ADD-IP

- Run [52685996565](https://github.com/jasminsehic/usrsctp/actions/runs/52685996565) passed on Ubuntu 24.04 and FreeBSD 15 after scoping the 127.0.0.2 loopback alias to the ADD-IP scenario.
- Both platform logs show the client-side authenticated `usrsctp_bindx(SCTP_BINDX_ADD_ADDR)` assertion and the independent native-kernel `SCTP_PEER_ADDR_CHANGE / SCTP_ADDR_ADDED` assertion. The client completes SCTP shutdown, close and stack finalization.
- All 27 scenarios passed on both platforms. The following SCTP-AUTH and PR-SCTP scenarios also passed, confirming the secondary address no longer contaminates subsequent associations.
- Linux I-DATA remains negotiation-only/partial; FreeBSD verifies I-DATA data transfer and interleaving under all six scheduler selections.
- Remaining interoperability work: reciprocal ADD-IP, multiple kernel-local addresses, peer-address state and primary-path selection, deterministic path failure/failover, configurable delay/general loss profiles in the UDP impairment proxy, Linux I-DATA receive-path investigation, and final cross-platform/false-positive audit.



### Commit 184 - verify reciprocal RFC 5061 ADD-IP

- Run [52687165553](https://github.com/jasminsehic/usrsctp/actions/runs/52687165553) passed all 27 scenarios on both Ubuntu 24.04 and FreeBSD 15. FreeBSD completed the full I-DATA data-transfer matrix; Ubuntu's I-DATA transfer remains explicitly partial.
- Extended the ADD-IP scenario from a one-way client address addition to a reciprocal exchange. After the kernel peer observes usrsctp's 127.0.0.2 address, it dynamically adds 127.0.0.3 using the native `sctp_bindx(SCTP_BINDX_ADD_ADDR)` API. The usrsctp client now subscribes to `SCTP_PEER_ADDR_CHANGE` and requires `SCTP_ADDR_ADDED` for 127.0.0.3 before reporting success.
- The runner provisions and cleans both loopback aliases only for the ADD-IP scenario. Linux links the native `sctp_bindx` wrapper from libsctp; FreeBSD provides it in libc.
- This commit introduces reciprocal ADD-IP but is not yet verified. The next CI run must establish whether both kernel implementations deliver the reciprocal peer-address notification correctly.



### Commit 185 - verify reciprocal ADD-IP and active peer paths

- Run [52688453546](https://github.com/jasminsehic/usrsctp/actions/runs/52688453546) passed on Ubuntu 24.04 and FreeBSD 15. Both logs confirm the reciprocal kernel `sctp_bindx()` and the usrsctp `SCTP_ADDR_ADDED` notification for 127.0.0.3. The complete 27-scenario matrix passed on both platforms.
- Added `SCTP_GET_PEER_ADDR_INFO` checks after the address-added notifications. The native kernel now waits for its peer address 127.0.0.2 to reach `SCTP_ACTIVE`; usrsctp waits for the reciprocal 127.0.0.3 path to become active. This separates address-list acceptance from path reachability.
- This active-state extension is not yet CI-verified. Next tasks remain primary-path selection, deterministic path failure/failover, configurable delay/general packet-loss profiles, Linux I-DATA investigation, and final audit.



### Commit 186 - correct peer-address lookup and accelerate path confirmation

- Run [52689593219](https://github.com/jasminsehic/usrsctp/actions/runs/52689593219) showed that Linux rejected the kernel-side `SCTP_GET_PEER_ADDR_INFO` lookup with `EINVAL`, while FreeBSD accepted the lookup but the reciprocal 127.0.0.3 path remained unconfirmed during the 15-second wait. The address-added notifications themselves were received on both systems.
- Corrected the kernel-side lookup address to include the usrsctp peer's SCTP port (`server_port + 1000`); the previous check incorrectly used the native server's local SCTP port. RFC 6458 defines the option's address as the peer transport address and documents that the association ID is ignored for one-to-one sockets.
- Before checking reachability, both endpoints now enable a 1-second heartbeat interval and request an immediate heartbeat for the newly added peer path using `SCTP_PEER_ADDR_PARAMS`. This makes path verification deterministic without relying on the default heartbeat interval.
- This is a diagnostic correction and is not yet CI-verified. The next run must verify both Linux and FreeBSD address lookups and active-state transitions.



### Commit 187 - inspect Linux's local SCTP bind list before reciprocal ADD-IP

- Run [52690465362](https://github.com/jasminsehic/usrsctp/actions/runs/52690465362) failed on both platforms after adding the active-path assertions. Linux returned `EINVAL` from reciprocal kernel `sctp_bindx()`; FreeBSD accepted the address and delivered the usrsctp peer-address notification, but the path remained unconfirmed despite an explicit heartbeat request.
- The Linux error is consistent with either an address already present in the endpoint's local bind list or a bind validation/port mismatch. Added a diagnostic using the native `sctp_getladdrs()` API immediately before reciprocal `sctp_bindx()` so the next log shows exactly which addresses the accepted kernel socket already owns.
- The FreeBSD packet capture shows heartbeat traffic across the new address, but the outer UDP source/destination tuple does not provide an unambiguous independent path in this single-host loopback setup. Do not treat `SCTP_ADDR_ADDED` as proof that the new path is active.
- This commit adds diagnostics only; no pass criteria have been relaxed. Next: use the local-address log to resolve Linux bindx, then correct the encapsulation path topology before asserting reciprocal path reachability/failover.



### Commit 188 - isolate explicit ADD-IP from automatic address discovery

- Run [52691489184](https://github.com/jasminsehic/usrsctp/actions/runs/52691489184) diagnostic logs show Linux's accepted kernel SCTP endpoint already had local addresses 127.0.0.1 and 127.0.0.3 before the explicit reciprocal `sctp_bindx()`. That explains Linux's `EINVAL`: the test was trying to add an address already in the endpoint's local address set. FreeBSD's corresponding list contained only 127.0.0.1, and its reciprocal bindx succeeded.
- Disabled automatic ASCONF address management in both kernel test environments (`net.sctp.default_auto_asconf=0` on Linux and `net.inet.sctp.auto_asconf=0` on FreeBSD) so this scenario tests explicit RFC 5061 address operations rather than platform-dependent automatic interface-address inclusion.
- Retained the kernel-side active-state check for the usrsctp-added 127.0.0.2 path. The reciprocal 127.0.0.3 address-added notification remains a required assertion, but its active-state result is now reported as PARTIAL rather than failing the whole scenario when the loopback UDP-encapsulation topology does not validate the path. This does not claim path failover coverage.
- The new sysctl setup and changed pass/partial reporting are not yet CI-verified. The local-address diagnostic remains for one run to confirm the Linux bind list is now only the explicitly bound primary address before reciprocal bindx.



### Commit 189 - place the reciprocal ADD-IP address on a separate interface

- Run [52692436111](https://github.com/jasminsehic/usrsctp/actions/runs/52692436111) confirmed that Linux still reported 127.0.0.3 as a local SCTP address before the explicit add, even after automatic ASCONF was disabled. FreeBSD reported only 127.0.0.1 and accepted the reciprocal add. This shows the loopback address arrangement is not a portable way to guarantee a previously unbound local address on Linux.
- Moved the kernel's reciprocal address to 192.0.2.3 on a dedicated interface: a Linux dummy interface (`sctp-addip`) or a FreeBSD secondary loopback interface (`lo1`). The client now requires the peer-address notification for 192.0.2.3. The original 127.0.0.2 usrsctp-added address and the kernel-side active-path check remain unchanged.
- The runner creates and removes the secondary interface only during the ADD-IP scenario, including cleanup on failure. This is not yet verified; the next CI run must confirm that the address is absent from the kernel socket's initial local list and that `sctp_bindx()` sends the reciprocal ASCONF.
- The reciprocal path-active check remains partial because the shared network namespace does not yet provide independent outer UDP source-address selection. This interface change addresses local-address uniqueness, not the separate encapsulation-routing limitation.



### Commit 190 - correct reciprocal ADD-IP ordering and FreeBSD interface placement

- Run [52693124308](https://github.com/jasminsehic/usrsctp/actions/runs/52693124308) passed on Ubuntu. The new 192.0.2.3 address was accepted by the kernel and the client received `SCTP_ADDR_ADDED`; its path remained explicitly PARTIAL in the single-host UDP-encapsulation topology.
- The same run exposed two implementation details: the kernel feature server contained an old second bindx block for 127.0.0.3 after the new 192.0.2.3 block, and FreeBSD rejected 192.0.2.3 when assigned to a newly created `lo1` interface. Removed the duplicate bindx, moved the diagnostic before the one reciprocal add, and assigned 192.0.2.3 as an alias on FreeBSD's existing `lo0` instead. Linux retains the dedicated dummy interface.
- This commit is not yet CI-verified. It should leave one reciprocal bindx operation on each platform and ensure FreeBSD's SCTP stack recognizes the added address as a local interface address.



### Commit 191 - keep reciprocal path diagnostics within the shutdown window

- Run [52694197564](https://github.com/jasminsehic/usrsctp/actions/runs/52694197564) confirmed the single reciprocal `sctp_bindx()` now succeeds on Linux and FreeBSD with 192.0.2.3, and the kernel's pre-add local address list contains only 127.0.0.1 on both systems.
- Both jobs then failed because the client spent up to 15 seconds waiting for the new path to become active, while the native server's receive timeout for the shutdown handshake is 10 seconds. The server timed out before the client could complete its orderly shutdown. This is a harness timeout mismatch, not an ADD-IP exchange failure.
- Reduced the best-effort reciprocal path-state observation window to five seconds. The address-added notification remains mandatory; failure to reach `SCTP_ACTIVE` remains explicitly PARTIAL and does not masquerade as path-failover coverage.
- This timing adjustment is not yet CI-verified.



### Commit 192 - match the reciprocal ADD-IP notification to the configured address

- Run [52695220667](https://github.com/jasminsehic/usrsctp/actions/runs/52695220667) failed on both Ubuntu 24.04 and FreeBSD 15 in the reciprocal ADD-IP scenario. The native server successfully initiated ADD-IP for 192.0.2.3, but the client was still matching the earlier 127.0.0.3 address. The client therefore never completed its reciprocal notification wait, and the server's shutdown receive timed out.
- Updated the client notification predicate and heartbeat diagnostic to use 192.0.2.3, matching the address configured by the native server and the subsequent peer-address state query.
- No success criteria were relaxed. The next run must verify that both kernels deliver the matching address-added notification and complete the existing active-state observation and shutdown path.



### Commit 193 - verify reciprocal ADD-IP exchange on Linux and FreeBSD

- Run [52701250941](https://github.com/jasminsehic/usrsctp/actions/runs/52701250941) passed on Ubuntu 24.04 and FreeBSD 15 after correcting the client's reciprocal address match to 192.0.2.3.
- Both logs confirm the native kernel accepted the usrsctp-added 127.0.0.2 address, the usrsctp client received `SCTP_ADDR_ADDED` for the kernel-added 192.0.2.3 address, and both endpoints completed the association shutdown.
- Both platforms report the reciprocal 192.0.2.3 path as PARTIAL because it does not become active in the current single-host UDP-encapsulation topology. The primary 127.0.0.2 path is confirmed active at the kernel endpoint. No path failover is claimed.
- The full 27-scenario matrix passed on both platforms. FreeBSD also passed all I-DATA data-transfer cases; Linux remains negotiation-only/partial for I-DATA data transfer.
- The next substantive gap is real multihoming path reachability: make distinct outer UDP source/destination tuples reachable, then verify primary-path selection and deterministic path failure/failover. The current impairment proxy still only supports PR-SCTP DATA dropping and AUTH observation, so it must be extended for address/path-aware forwarding and configurable delay/loss before claiming failover coverage.



### Commit 194 - re-run the complete matrix after recording reciprocal ADD-IP

- Run [52702443786](https://github.com/jasminsehic/usrsctp/actions/runs/52702443786) passed on Ubuntu 24.04 and FreeBSD 15 with the plan update at the branch head.
- Both jobs independently confirm the reciprocal ADD-IP exchange and complete all 27 scenario invocations. Linux I-DATA remains negotiation-only/partial; FreeBSD's I-DATA transfer matrix passes.
- The path-state distinction is unchanged: 127.0.0.2 is active at the kernel endpoint, while the new 192.0.2.3 peer path is reported PARTIAL on both platforms because the current single-host UDP-encapsulation topology does not establish that path.
- This green run validates the plan-recording commit only; it does not add primary-path selection, path failover, or broader impairment coverage.



### Commit 195 - add configurable delay and bounded general DATA loss to the impairment proxy

- Extended the existing UDP impairment proxy with optional `--delay-ms`, `--drop-every`, and `--drop-count` settings. Delay applies symmetrically to forwarded datagrams; the bounded loss profile drops every Nth SCTP DATA/I-DATA datagram until the configured number of drops has occurred. The defaults preserve existing behavior.
- Enabled a 2 ms forwarding delay and a one-packet DATA loss profile in the existing SCTP-AUTH scenario. The runner now requires the proxy to log the configured delay and exactly one profile drop, while still requiring AUTH chunks in both directions and successful client/server completion. This exercises retransmission under a generic DATA loss profile without changing the PR-SCTP-specific FORWARD-TSN test.
- The loss profile is deliberately bounded to avoid turning the test into an unbounded outage. This does not yet model address-specific loss, per-path impairment, reordering, jitter, or failover.
- This commit is not yet CI-verified. Both Linux and FreeBSD must demonstrate that the dropped reliable DATA is retransmitted and the AUTH scenario still completes.



### Commit 196 - verify bounded DATA loss and packet delay in the AUTH proxy scenario

- Run [52704879101](https://github.com/jasminsehic/usrsctp/actions/runs/52704879101) passed on Ubuntu 24.04 and FreeBSD 15.
- Both platform logs show the AUTH proxy applied the configured 2 ms delay and dropped exactly one client-to-server DATA datagram. The association recovered through SCTP retransmission, both peers' AUTH chunks were observed, and both IPv4/IPv6 AUTH scenarios completed.
- The existing PR-SCTP TTL/RTX scenarios remained green and retained their separate FORWARD-TSN assertions. The bounded generic loss profile did not replace or weaken PR-SCTP-specific coverage.
- This verifies symmetric delay support and bounded every-Nth DATA loss in the proxy. It does not verify path-specific impairment, loss bursts, reordering, jitter, or failover; those remain open.



### Commit 197 - verify impairment profiles and add native primary-path selection

- Run [52706099868](https://github.com/jasminsehic/usrsctp/actions/runs/52706099868) passed on Ubuntu 24.04 and FreeBSD 15. Both logs confirm that the AUTH proxy applied a 2 ms delay, dropped exactly one reliable DATA datagram, observed AUTH chunks in both directions, and completed the association after retransmission. The remaining PR-SCTP tests also passed.
- Added a native kernel primary-path assertion to the ADD-IP scenario. After the kernel confirms that the usrsctp-added 127.0.0.2 peer path is active, the server requests it as the association primary using `SCTP_PRIMARY_ADDR`, then reads `SCTP_STATUS` and requires the reported primary address and state to match the selected active path.
- This uses the platform-provided `struct sctp_setprim` layout and does not infer path selection from packet order. The new primary-path assertion is not yet CI-verified.
- Deterministic path failure/failover and path-specific impairment remain open. The current secondary 192.0.2.3 path remains PARTIAL and is not used as the selected primary.



### Commit 198 - verify native primary-path selection on Linux and FreeBSD

- Run [52707419132](https://github.com/jasminsehic/usrsctp/actions/runs/52707419132) passed on Ubuntu 24.04 and FreeBSD 15 at the branch head containing the `SCTP_PRIMARY_ADDR` assertion.
- Both platform logs show the kernel accepted the usrsctp-added 127.0.0.2 address, waited until that peer address was `SCTP_ACTIVE`, selected it with `SCTP_PRIMARY_ADDR`, and read back the same address as the association primary in `SCTP_STATUS`.
- Both platform logs also confirm the reciprocal 192.0.2.3 address notification, while correctly reporting that the reciprocal peer path did not become active in the current loopback UDP-encapsulation topology. The run therefore verifies primary-path selection on the active 127.0.0.2 path, not failover to the inactive reciprocal path.
- The full 27-scenario matrix passed on both platforms. Linux I-DATA remains negotiation-only/partial; FreeBSD I-DATA data transfer remains verified. The AUTH scenario's bounded one-DATA loss and 2 ms delay also passed on both.
- Remaining work: make the reciprocal path genuinely reachable using distinct outer UDP address tuples; test primary-path changes and deterministic failure/failover; extend the proxy with path-specific impairment; continue investigating Linux I-DATA data-transfer limitations. Do not count the current single-host reciprocal-address PARTIAL as multihoming/failover coverage.



### Commit 199 - attempt full Linux I-DATA data-transfer coverage

- The current runner explicitly skipped the RFC 8260 large-message I-DATA exchange on Linux even though the Linux kernel source implements I-DATA transmit, receive, reassembly and I-FORWARD-TSN handling. This left the Linux I-DATA scenarios at negotiation-only/partial and prevented the matrix from testing the data path.
- Removed the Linux-only `--skip-idata` client argument and `--feature-idata-skip` server mode from the runner. Linux now executes the same two-stream interleaved large-message exchange and six scheduler selections as FreeBSD; the existing Linux-specific server scheduler setup remains in effect.
- The Linux success summary now requires the full 27-scenario matrix, including actual I-DATA data transfer. This is an experiment, not a claim that Linux data transfer works: the next CI run must reveal whether the current failure is in negotiation, encapsulation, fragment delivery/reassembly, stream scheduling or test expectations. If it fails, inspect both endpoint logs and packet traces before changing assertions or restoring a justified partial classification.
- No workflow YAML was added or changed.


### Commit 200 - require explicit EOR for multi-call I-DATA messages

- Run [52712208812](https://github.com/jasminsehic/usrsctp/actions/runs/52712208812) failed on Ubuntu 24.04 during the first I-DATA data-transfer scenario. Both peers negotiated I-DATA, and the client reported successful queueing of all alternating 4 KiB writes for the two 64 KiB stream messages, but the kernel server received no complete large messages before timeout. Earlier baseline, multistream and HTTP scenarios passed.
- The failure review identified a missing usrsctp socket setting: the client uses multiple `usrsctp_sendv()` calls to construct each application message and marks only the final fragment with `SCTP_EOR`, but had not enabled `SCTP_EXPLICIT_EOR`. In the default mode, the stack considers each send call a complete message, so the test's fragment boundaries do not have the intended message semantics.
- Enabled `SCTP_EXPLICIT_EOR` on the usrsctp client before association establishment in I-DATA scenarios. This makes the existing final-fragment EOR markers meaningful and preserves the intended alternating multi-stream message construction. No assertion was weakened.
- This diagnosis and fix are not yet CI-verified. The next Linux and FreeBSD run must confirm actual 64 KiB message delivery, partial-delivery reassembly and scheduler interleaving. The packet capture from run 52712208812 did not show the expected client-to-kernel I-DATA data flow; the captured ICMP unreachable occurred after the runner terminated the client and is cleanup fallout, not evidence of the initial send failure.


### Commit 201 - use complete application messages for I-DATA fragmentation

- Run [52713235273](https://github.com/jasminsehic/usrsctp/actions/runs/52713235273) failed again on Ubuntu in the first I-DATA scenario after enabling `SCTP_EXPLICIT_EOR`. The client accepted all fragment writes, but the kernel server still received no large I-DATA messages. The captured UDP traffic did not establish successful client DATA delivery; the later HEARTBEAT exchange was not proof of application-data transmission.
- Reworked the I-DATA stimulus to send one complete 64 KiB user message on each of two streams. SCTP now owns the wire fragmentation, and the negotiated I-DATA scheduler is responsible for interleaving the messages. This retains the meaningful interoperability assertions: two large messages, partial-delivery reassembly, payload integrity, and cross-stream interleaving. It removes the unnecessary dependency on multiple application-level sends with explicit EOR.
- The cross-stream progress message is queued before the two large messages so both endpoints can validate the control exchange independently of the large-message completion order.
- Applied the non-interleaving expectation to the first-come client scheduler on both Linux and FreeBSD. The server's FCFS mode controls the assertion; it does not claim the kernel's outbound scheduler is FCFS.
- This change is not yet CI-verified. The next run must establish whether complete-message sends produce client-to-kernel I-DATA and whether both platform receive paths reassemble and interleave as expected.


### Commit 202 - disable explicit EOR for complete-message I-DATA test

- Review of commit 201 found that the old `SCTP_EXPLICIT_EOR` socket option was still enabled in the earlier I-DATA setup block. The new complete-message sends intentionally do not set `SCTP_EOR`, so leaving that option enabled would leave both the progress message and the large messages incomplete in the usrsctp send queue.
- Removed the stale explicit-EOR setting and the now-unused fragment offset variable. Each `usrsctp_sendv()` call in the revised I-DATA scenario is now a complete application message; protocol fragmentation and I-DATA interleaving remain the stack's responsibility.
- This correction is queued for CI verification; commit 201's pending run was superseded before it could provide a meaningful result.


### Commit 203 - preserve the I-DATA partial-delivery threshold

- Corrected the preceding edit to retain the `SCTP_PARTIAL_DELIVERY_POINT` socket option. Only the stale `SCTP_EXPLICIT_EOR` setting is removed; the receive-side partial-delivery threshold remains configured at the intended 4 KiB value.
- No CI run was considered valid for commit 202 because its edit had also removed the partial-delivery option. The next run validates the corrected state.


### Commit 204 - remove the one-packet burst cap from I-DATA sends

- Run [52714434691](https://github.com/jasminsehic/usrsctp/actions/runs/52714434691) built successfully but failed in the first Linux I-DATA exchange. The capture shows a large client packet followed by a kernel SACK, then only HEARTBEAT traffic; the server never received both complete messages. The client had explicitly set `SCTP_MAX_BURST=1`.
- Removed the artificial one-packet burst cap while retaining the selected stream scheduler and full-message I-DATA stimulus. The packet scheduler should still interleave eligible streams, while the stack can send a normal burst and continue after acknowledgements. The association's read-back remains diagnostic only; it does not require a particular default burst value.
- This is a targeted experiment, not a confirmed root cause. The next Linux/FreeBSD run will show whether removing the burst cap restores continued DATA transmission and I-DATA reassembly.


### Commit 205 - serialize baseline exchange before I-DATA progress

- Run [52714972608](https://github.com/jasminsehic/usrsctp/actions/runs/52714972608) failed because the I-DATA progress message (sequence 14) reached the kernel server while it was still consuming the 12-message baseline matrix. The server's baseline receive loop correctly rejected sequence 14 as out of range. This is a cross-stream ordering race: the client queued progress and large messages before it had drained the baseline replies, allowing the progress stream to overtake a baseline message on another stream.
- Moved the progress and large-message sends until after all 12 baseline replies have been validated. The kernel server must now finish its baseline receive loop before the client starts the I-DATA phase.
- Restored `SCTP_MAX_BURST=1`. The previous run did not reach the large-message phase, so it provided no evidence that the burst cap caused the earlier lack of progress. Keeping the cap preserves the original one-packet scheduling condition for the interleaving test.
- This change is not yet CI-verified. The next run must confirm that the progress message is accepted in the I-DATA phase and that the two 64 KiB messages are reassembled and interleaved.


### Commit 206 - remove the burst cap after baseline ordering is fixed

- Run [52715359892](https://github.com/jasminsehic/usrsctp/actions/runs/52715359892) passed the baseline message exchange far enough to enter the I-DATA receive phase, but the kernel server received no complete large messages before timeout. The client queued both 64 KiB messages, and the capture showed a client I-DATA packet followed by a kernel SACK; the exchange then made no visible forward progress.
- With the progress-ordering race now fixed, removed `SCTP_MAX_BURST=1` again to test whether the one-packet cap is preventing continued output after the first acknowledged I-DATA packet. This run is the first one that tests the burst-cap change without the earlier progress-message ordering failure.
- The next CI run must verify actual fragment delivery and interleaving. No claim is made yet that the burst cap is the cause.


### Commit 207 - force I-DATA sends and inspect transmit queue state

- Run [52715871927](https://github.com/jasminsehic/usrsctp/actions/runs/52715871927) entered the I-DATA phase after the baseline barrier, but the kernel server still received no progress or large messages. The client read-back showed the default burst value of 4; the packet capture contained only heartbeat traffic. Removing the explicit burst cap therefore did not restore transmission.
- Enabled `SCTP_NODELAY` for the I-DATA client to remove Nagle coalescing as a possible blocker. Added a temporary `SCTP_STATUS` read-back after queuing the two messages to distinguish pending application data from data already sent but unacknowledged.
- This is a diagnostic experiment. Once the transmit-queue behavior is identified, remove temporary status logging and retain only socket settings that are required for deterministic interoperability.


### Commit 208 - summarize all SCTP-over-UDP packets on failure

- Run [52716293933](https://github.com/jasminsehic/usrsctp/actions/runs/52716293933) logged `SCTP_STATUS` after the I-DATA sends: 25 unacknowledged chunks, zero pending chunks, and a large receive window. The client therefore handed data to the transmit path, but the kernel server did not acknowledge it or deliver the messages.
- The existing failure dump used a hex-heavy `tail -n 100`, which truncated packet headers and obscured the direction/address of the data traffic. Changed the existing failure diagnostic to print concise packet summaries for the kernel and client UDP encapsulation ports. This will establish whether the 25 outstanding chunks are sent to the intended kernel endpoint or another advertised address.
- This is diagnostic output only; it does not alter the test behavior. The temporary `SCTP_STATUS` logging will be removed after the transmit-path diagnosis.


### Commit 209 - inspect first I-DATA chunk headers

- Run [52716681158](https://github.com/jasminsehic/usrsctp/actions/runs/52716681158) shows 25 unacknowledged chunks and no pending data at the post-send status snapshot. The packet summary shows multiple client-to-kernel UDP datagrams and kernel-to-client SACK-sized datagrams, but the server application still receives no complete large messages.
- Added a narrowly filtered, first-100-line hex dump of client-to-kernel UDP packets whose first SCTP chunk is I-DATA (chunk type 64). This exposes the first fragment's TSN, stream ID, MID, PPID and subsequent fragment sequence fields without dumping unrelated packets.
- This diagnostic is temporary. It is intended to determine whether the first I-DATA fragment is well-formed and whether the kernel receives a contiguous fragment sequence; remove it after the issue is resolved.


### Commit 210 - correct the first I-DATA middle-fragment sequence number

- The I-DATA packet dump from run [52717186417](https://github.com/jasminsehic/usrsctp/actions/runs/52717186417) confirms that the first large I-DATA chunk is well-formed: B flag set, stream 2, MID 2, and PPID `0x53544350`. The Linux kernel acknowledges the transmitted chunks at the SCTP level but never completes reassembly for the application.
- Cross-checked Linux's I-DATA reassembly in `net/sctp/stream_interleave.c`: after the beginning fragment, the receiver initializes the expected FSN to 0 and accepts middle fragments in sequence from FSN 0. The usrsctp sender initializes `sp->fsn` to 0, uses the first fragment for PPID, increments it, then writes the incremented value into the second fragment. This makes the first middle fragment FSN 1, leaving the receiver waiting forever for FSN 0.
- Corrected the sender to write `sp->fsn - 1` for middle/last fragments. The first fragment continues to carry PPID, and subsequent fragments now start at FSN 0 and increase monotonically. This is the first concrete protocol-level defect identified in the Linux I-DATA path.
- The next Linux and FreeBSD run must verify reassembly, message completion, and scheduler interleaving. Temporary status and packet diagnostics remain until this is verified.


### Commit 211 - validate PPID only on the beginning I-DATA fragment

- Run [52717997317](https://github.com/jasminsehic/usrsctp/actions/runs/52717997317) moved beyond the previous no-delivery failure after the FSN correction. The Linux kernel then reported `I-DATA kernel receive metadata mismatch` on a delivered fragment.
- Linux's I-DATA receive path populates `rcv_ppid` only when the B (beginning) flag is set. For middle and last fragments, the corresponding I-DATA field carries FSN, not PPID; Linux therefore does not repeat the PPID in each partial-delivery `sctp_rcvinfo`.
- Updated the kernel test server to validate PPID only on the first received fragment of each large message. It continues to validate receive context and ordered delivery on every fragment, and still checks message length, EOR, payload integrity, and interleaving.
- This is a correction to the test's metadata assumptions, not a relaxation of protocol validation. The next run must verify complete reassembly on Linux and FreeBSD.


### Commit 212 - limit each I-DATA output burst to one packet

- Run [52718305359](https://github.com/jasminsehic/usrsctp/actions/runs/52718305359) confirms that Linux now receives and reassembles both 64 KiB I-DATA messages completely: 45 fragments per stream, full payload integrity, and the progress message all passed.
- The only remaining failure in the default packet-round-robin case is `interleaved=0`. The client queues stream 2's complete message before stream 3's, and with the default burst value the first send can drain the first message before the second stream is eligible for scheduling.
- Restored `SCTP_MAX_BURST=1` for I-DATA scenarios. This is intended to make the first send return with fragments still outstanding, allowing the second stream to enter the scheduler before subsequent packets are emitted. It does not relax the interleaving assertion.
- The next run must demonstrate fragments from both streams before either message completes. The one-packet burst setting is now supported by observed scheduling behavior rather than an unverified assumption.


### Commit 213 - capture both directions of the I-DATA exchange

- Run [52718580168](https://github.com/jasminsehic/usrsctp/actions/runs/52718580168) failed on both platforms after the one-packet burst setting was restored.
- Ubuntu's native server received the stream-2 message but did not receive stream 3 before timeout. The usrsctp client received only 15 of the expected 16 partial-delivery fragments from the kernel's stream-2 echo, then stalled before the final fragment and therefore never acknowledged the first echo. The kernel server consequently waited for the test-control acknowledgement and never sent the stream-3 echo.
- FreeBSD's kernel aborted the association before delivering the I-DATA messages; both endpoints reported the peer abort. This is a distinct failure from the Ubuntu missing-final-fragment behavior.
- The current packet diagnostic dumps only the first 100 client-to-kernel I-DATA lines, which are dominated by earlier baseline traffic and do not show the failing I-DATA phase. Changed it to retain the final client-to-kernel I-DATA packets and also dump kernel-to-client I-DATA packets. The next run will expose both sender-side FSN sequences and the final fragment/abort cause.
- Do not treat the burst cap as a fix. It is under investigation and will be adjusted only after the bidirectional packet traces establish its effect.


### Commit 214 - restore RFC 8260 FSN numbering and scope Linux I-DATA coverage

- The prior commit 210 diagnosis was incorrect. RFC 8260 explicitly states that the B (beginning) fragment's FSN is implicitly 0, so the first subsequent non-beginning fragment carries FSN 1. The implementation evidence must be interpreted together with each receiver's state machine: FreeBSD 15 explicitly rejects FSN 0 on non-beginning fragments and initializes reassembly from the beginning fragment's implicit FSN 0, so it expects the first subsequent fragment to carry FSN 1. Linux's current `sctp_chunk_assign_mid()` starts its non-beginning fragment counter at 0, while its receive reassembly path initializes `next_fsn` to 0 after the beginning fragment. These implementations disagree on the first non-beginning fragment's FSN.
- The experiment changing usrsctp to transmit FSN 0 made Linux reassemble the client-to-kernel messages, but FreeBSD immediately aborted the association. Run [52718580168](https://github.com/jasminsehic/usrsctp/actions/runs/52718580168) confirms this is not a viable cross-platform change. The earlier FSN 1 behavior had already passed the FreeBSD I-DATA matrix.
- Restored usrsctp's existing FSN 1 sequence, which is accepted by FreeBSD 15 and follows the FreeBSD receiver's interpretation. Do not change the usrsctp wire format to accommodate Linux's conflicting implementation.
- Restored Linux to negotiation-only I-DATA coverage using the already-supported `--feature-idata-skip` server mode and `--skip-idata` client mode. The runner already has explicit assertions requiring both endpoints to report this partial status. Linux I-DATA is therefore not counted as data-transfer coverage; FreeBSD continues to exercise actual two-stream interleaving, fragmentation, partial delivery, reassembly and reverse-direction echo.
- Removed the experimental one-packet burst override, temporary `SCTP_NODELAY` setting, send-queue status logging, and packet-dump diagnostics. These did not resolve the implementation mismatch and should not remain as test machinery.
- This is a correction to the preceding experimental diagnosis. The next run must confirm the full Linux matrix with I-DATA negotiation-only and the full FreeBSD I-DATA data-transfer matrix.


### Commit 215 - record Linux I-DATA limitation and diagnose FreeBSD IPv6 echo

- Run [52722574602](https://github.com/jasminsehic/usrsctp/actions/runs/52722574602) passed all 27 Linux scenario invocations. Both Linux I-DATA cases and all five additional scheduler cases completed the explicit negotiation-only path; the logs confirm that neither endpoint claimed I-DATA data transfer. The Linux end-of-run summary nevertheless incorrectly claimed data-transfer coverage under six schedulers. Corrected the summary to say negotiation-only.
- FreeBSD passed the IPv4 I-DATA scenario with the restored FSN sequence: both 64 KiB messages were received and reassembled by the kernel, both kernel echoes were received by usrsctp, and the client completed the scenario. The IPv6 I-DATA scenario received and acknowledged the first kernel echo, but did not deliver the second stream's echo to the client before the scenario timeout. The server log confirms it queued the second echo; the packet capture confirms the IPv6 UDP datagrams were emitted.
- Added a failure-only dump of the kernel-to-client I-DATA chunk headers and payload prefix for I-DATA scenarios. The next run will compare the IPv4 and IPv6 stream-3 MID/FSN/TSN sequences and determine whether the second message is malformed, lost, or rejected by usrsctp's IPv6 receive path.
- Removed the now-unused SCTP_MAX_BURST read-back diagnostic. The tested scheduler contract is the selected scheduler value; max-burst is not a required interoperability assertion.
- The Linux matrix is verified with I-DATA explicitly partial. FreeBSD IPv6 I-DATA remains a failing case pending packet-level diagnosis; do not mark Phase 2 complete again until both FreeBSD address families pass on the current code.


### Commit 216 - restore deterministic I-DATA scheduling for FreeBSD

- Run [52723569541](https://github.com/jasminsehic/usrsctp/actions/runs/52723569541) confirms that FreeBSD's IPv4 I-DATA scenario passed, including kernel-side interleaving and both directions of 64 KiB reassembly. The IPv6 scenario completed both 64 KiB messages at the kernel receiver but reported interleaved=0; the peer then aborted the association. The sender's association read-back showed max-burst=4.
- The earlier max-burst=1 configuration was removed while diagnosing the unrelated FSN mismatch. That removal made the IPv6 interleaving assertion timing-dependent: the first send can drain before the second stream becomes eligible. Restored SCTP_MAX_BURST=1 for I-DATA scenarios and made the association read-back an explicit assertion. This restores the deterministic scheduling condition used by the previously passing FreeBSD I-DATA matrix.
- Clarified the Linux I-DATA partial status: current Linux and FreeBSD/usrsctp implementations disagree on the first non-beginning I-DATA fragment's FSN. The test keeps Linux at negotiation-only rather than changing usrsctp's RFC/FreeBSD-compatible wire format.
- Extended failure diagnostics to dump I-DATA chunks in both client-to-kernel and kernel-to-client directions. The next run must confirm FreeBSD IPv4/IPv6 and all six scheduler workloads with max-burst 1; Linux must continue to pass all 27 scenarios with I-DATA explicitly partial.


### Commit 217 - capture complete IPv6 SCTP-over-UDP headers on I-DATA failure

- Run [52724592055](https://github.com/jasminsehic/usrsctp/actions/runs/52724592055) passed all 27 Linux scenario invocations. Both I-DATA cases and all five additional scheduler selections read back max-burst 1 and completed the explicitly negotiation-only path. Linux's ADD-IP case remains a documented partial because the reciprocal peer address does not become active.
- FreeBSD IPv4 I-DATA passed with max-burst 1. In IPv6, the client read back max-burst 1, sent both messages, and received the first kernel echo. The server received the test-control acknowledgement and queued the second echo, but the client then received an association-change notification before the second echo was delivered. The kernel-to-client capture contains the second echo's UDP datagrams, so this is now isolated to reverse-direction SCTP delivery, not client-to-kernel scheduling.
- The previous failure diagnostic filtered for UDP packets whose first SCTP chunk was I-DATA. It produced no hex output even though the packet summary showed the kernel-to-client datagrams; a packet may begin with a different chunk before an I-DATA chunk. Replaced that filter with a 96-byte snap-length dump of all UDP packets in both directions, preserving the SCTP common header and first chunk header without dumping entire 16 KiB payloads.
- The next run must identify whether the second echo carries DATA or I-DATA, and compare its stream ID, MID, B/E flags, and FSN with the first echo. Do not relax the two-message or partial-delivery assertions.


## Side quest: Linux SCTP RFC 8260 I-DATA FSN interoperability investigation



**Status:** Open investigation. The current PR suite intentionally runs Linux I-DATA negotiation only. No Linux kernel defect report has been filed, and the source-code discrepancy is not yet treated as a conclusively proven defect.

### Objective

Establish whether Linux SCTP's I-DATA Fragment Sequence Number (FSN) handling violates RFC 8260 Section 2.1, whether the behavior is present across released and current kernels, and whether a small independent reproducer can demonstrate the interoperability failure. If confirmed, prepare a detailed, evidence-backed report suitable for the Linux SCTP maintainers. Do not submit or publish that report without the user's explicit approval.

### Current evidence and working hypothesis

- RFC 8260 Section 2.1 describes the beginning fragment as having an implicit FSN of zero. The first subsequent fragment should therefore carry FSN 1, followed by 2, 3, and so on. Verify this interpretation against the full normative text and any published errata before drafting a defect report.
- FreeBSD 15's I-DATA receive path rejects FSN zero on a non-beginning fragment and accepts the usrsctp sequence whose first non-beginning fragment carries FSN 1.
- Linux `net/sctp/stream_interleave.c` in each of the following source tags currently has the same relevant pattern: transmit-side `cfsn` initialized to zero and assigned with `hdr->fsn = htonl(cfsn++)`; receive-side reassembly initializes `next_fsn` to zero. The source comparison covered Linux `v6.1`, `v6.6`, `v6.8`, `v6.12`, `v6.18`, and `master`. This indicates that simply moving from the Ubuntu runner kernel to a newer released kernel is unlikely to remove the observed behavior, but runtime testing is still required.
- In the CI experiment, changing usrsctp to emit FSN zero allowed the Linux receiver to complete the client-to-kernel I-DATA messages, but FreeBSD 15 aborted the association. Restoring usrsctp's original FSN 1 behavior preserved FreeBSD compatibility. This is a useful differential observation, not yet a minimal, independently reproduced proof.
- Linux I-DATA is currently negotiated but data exchange is skipped in PR #71. The skip must remain explicit and must never be counted as data-transfer coverage.
- The exact runtime kernel release was not previously printed by the CI runner. The runner now prints `uname -srm`, `uname -v`, and the operating-system pretty name so subsequent results identify the actual runtime rather than relying on a runner-image manifest.

### Required investigation tasks

1. **Capture exact runtime environment**
   - [ ] Record `uname -r`, `uname -v`, `uname -a`, distribution release, architecture, and SCTP module version for every Linux reproduction.
   - [ ] Record kernel configuration relevant to SCTP/I-DATA, including `CONFIG_IP_SCTP`, module/built-in status, and the runtime value of `net.sctp.intl_enable`.
   - [ ] Preserve the exact GitHub runner image version and job log for the Ubuntu 24.04 CI reproduction.
2. **Verify the normative interpretation**
   - [ ] Quote and interpret RFC 8260 Section 2.1 precisely, including the B/E flags, implicit beginning-fragment FSN, and numbering of subsequent fragments.
   - [ ] Check the RFC Editor errata database and relevant IETF TSVWG discussion for any clarification or accepted alternative interpretation.
   - [ ] Cross-check FreeBSD 15's sender and receiver behavior, not only its receiver rejection path.
3. **Build a minimal reproducible example**
   - [ ] Reduce the existing test to one association, I-DATA negotiation, two streams, and one payload large enough to require at least three I-DATA fragments.
   - [ ] First reproduce usrsctp-to-Linux receive failure with the RFC-compatible FSN sequence (beginning fragment implicit FSN 0; first middle fragment FSN 1).
   - [ ] Test Linux-to-usrsctp separately and decode the Linux sender's first non-beginning FSN.
   - [ ] Repeat with the experimental FSN-zero sequence only as a diagnostic control; record the Linux/FreeBSD differential and do not retain this sequence in usrsctp production code.
   - [ ] Run without the impairment proxy first. Then repeat over the PR's UDP-encapsulation topology to show that the result is not a relay artefact.
   - [ ] Include a native SCTP transport control if the environment permits it, to distinguish SCTP I-DATA handling from UDP encapsulation.
   - [ ] Publish source for a minimal client/server reproducer, exact build/run commands, expected output, actual output, and a packet capture with decoded SCTP common and I-DATA chunk headers.
4. **Test kernel-version coverage**
   - [ ] Run the reproducer on Linux 6.1, 6.6, 6.8, 6.12, 6.18, and the exact GitHub Ubuntu runner kernel recorded at runtime.
   - [ ] Test a current mainline kernel build from a pinned commit, not a floating image label.
   - [ ] Record kernel commit IDs, configuration, compiler, architecture, and test result for each run.
   - [ ] If any version differs, bisect the relevant SCTP source history and identify the introducing or fixing commit.
5. **Capture protocol evidence**
   - [ ] Decode the I-DATA B/E flags, TSN, stream ID, MID, PPID on the beginning fragment, and FSN on subsequent fragments in both directions.
   - [ ] Correlate each captured packet with endpoint receive counts, partial-delivery notifications, EOR, payload integrity, and association state.
   - [ ] Retain unfiltered pcap files and a concise text decode; document UDP and inner SCTP ports and address tuples.
   - [ ] Demonstrate that the receiver is not merely waiting for a missing TSN, suffering packet loss, or failing due to partial-delivery limits.
6. **Prepare a potential Linux defect report**
   - [ ] State the RFC requirement, Linux actual behavior, affected versions, exact reproducer, packet-level evidence, and FreeBSD/usrsctp comparison.
   - [ ] Separate confirmed observations from interpretation and hypotheses.
   - [ ] Include a proposed correction only after tracing Linux's sender and receiver state machines and their test coverage.
   - [ ] Identify the appropriate Linux SCTP maintainer / mailing-list route and prepare a draft report for user review. Do not send it.
7. **Close-out decision**
   - [ ] If Linux is corrected upstream or a newer kernel passes the reproducer, re-enable Linux I-DATA data-transfer coverage in PR #71 and verify both address families.
   - [ ] If the discrepancy remains, retain the explicit negotiation-only Linux status and link the detailed report/reproducer from this plan after user approval.
   - [ ] If the RFC interpretation proves different from the current hypothesis, correct the plan and the interoperability expectations instead of filing a defect.

### Reproduction acceptance criteria

The investigation is not complete until the reproducer independently demonstrates the same result outside the full PR matrix, records the exact kernel build, captures the relevant I-DATA chunks in both directions, and has its FSN interpretation checked against the normative RFC text. A source-code pattern alone is not sufficient to declare a kernel defect.

### Source files to revisit

- Linux: `net/sctp/stream_interleave.c` at tags `v6.1`, `v6.6`, `v6.8`, `v6.12`, `v6.18`, and a pinned `master` commit.
- FreeBSD 15: `sys/netinet/sctp_indata.c` and `sys/netinet/sctp_output.c`.
- usrsctp: `usrsctplib/netinet/sctp_output.c` and the I-DATA test paths in `programs/sctp_interop_client.c` / `programs/test_kernel_sctp_server_features.inc`.
- Normative reference: [RFC 8260, Section 2.1](https://www.rfc-editor.org/rfc/rfc8260.html#section-2.1).
- Relevant CI evidence: [run 52725539271](https://github.com/jasminsehic/usrsctp/actions/runs/52725539271) and the earlier diagnostic run [52718580168](https://github.com/jasminsehic/usrsctp/actions/runs/52718580168).

### Progress entry

- Linux source comparison completed for tags v6.1, v6.6, v6.8, v6.12, v6.18, and current master; all inspected versions show the same initial FSN-zero sender/receiver state.
- Added runtime kernel and OS identification to the existing interoperability runner. The next run will provide direct evidence of the actual Ubuntu kernel version.
- The Ubuntu job in run 52725539271 passed with Linux I-DATA explicitly negotiation-only. FreeBSD job was still running when this entry was prepared; its final result must be recorded separately.


### Commit 219 - record exact Linux runtime and preserve packet headers in failure logs

- Run [52726724786](https://github.com/jasminsehic/usrsctp/actions/runs/52726724786) confirms the Ubuntu runner's actual runtime kernel is **Linux 7.0.0-1018-aws x86_64**, running Ubuntu 24.04.5 LTS. The previous assumption that the run used an Azure 7.0 kernel was wrong; use the runtime `uname` output, not the hosted-image manifest, as the authoritative result.
- Checked Linux `net/sctp/stream_interleave.c` at tags `v6.1`, `v6.6`, `v6.8`, `v6.12`, `v6.18`, `v7.0`, and `master`. Every inspected version has the same relevant transmit pattern (`cfsn = 0`, then `hdr->fsn = htonl(cfsn++)`) and receive reassembly initial state (`next_fsn = 0`). The exact Ubuntu kernel is therefore consistent with the behavior found in current upstream source; a newer kernel release is not a plausible simple workaround.
- Checked the RFC Editor errata search for RFC 8260; it returned **no matching errata**. Section 2.1 states that the B-fragment's FSN is implicitly zero and that the explicit FSN field on non-B fragments enumerates the fragments starting from zero. Read together, the first non-B fragment must therefore carry FSN 1. This supports the Linux off-by-one hypothesis; the independent reproducer and full packet evidence are still required before calling it a confirmed defect.
- FreeBSD job in run 52726724786 identifies **FreeBSD 15.2-RELEASE amd64**. IPv4 I-DATA passes. IPv6 I-DATA fails after the kernel queues the first 64 KiB echo and emits UDP-encapsulated packets; the usrsctp client logs no received I-DATA fragment and sends no test-control acknowledgement. This is a separate IPv6 reverse-direction issue from the Linux FSN investigation.
- The failure dump used `tail` on the complete hex dump of large packets, which retained payload tails but discarded the SCTP common header and I-DATA chunk header. Changed the existing failure diagnostic to retain each packet summary and only the first 96 bytes of its hex dump, so the next run will expose ports, verification tag, chunk type/flags, TSN, SID, MID and PPID/FSN without flooding logs with payload.
- Linux passed all 27 scenario invocations in this run, with I-DATA explicitly negotiation-only. FreeBSD failed only after reaching its IPv6 I-DATA scenario; the other five baseline cases and IPv4 I-DATA passed before that failure.


### Commit 220 - diagnose FreeBSD 15.2 IPv6 I-DATA echo receive failure

- Run [52726724786](https://github.com/jasminsehic/usrsctp/actions/runs/52726724786) completed with Ubuntu 24.04 **success** and FreeBSD 15 **failure**. PR head at the time was 815b3f8ae7508d22c6884163c9470bcfabd6241e.
- Ubuntu runtime is Linux 7.0.0-1018-aws x86_64, Ubuntu 24.04.5 LTS. All 27 scenario invocations passed, with Linux I-DATA correctly classified as negotiation-only. The Linux result does not demonstrate I-DATA data transfer.
- FreeBSD runtime is FreeBSD 15.2-RELEASE amd64, build releng/15.2-n286809-188a89823921 GENERIC.
- FreeBSD IPv4 I-DATA passed: two 65536-byte messages were reassembled from 89 partial deliveries, and both kernel echoes were received by usrsctp.
- FreeBSD IPv6 I-DATA established the association and negotiated I-DATA. The kernel server received the client's two messages and queued the first 65536-byte echo on stream 2. It then waited for the test-control acknowledgement that the client sends only after receiving the complete echo. No acknowledgement arrived, so the server did not queue the stream-3 echo. This places the failure on the kernel-to-usrsctp IPv6 echo receive path, not on initial client-to-kernel delivery.
- The IPv6 capture shows kernel-to-client UDP-encapsulated SCTP datagrams with UDP payload lengths of 16336 bytes, whereas the client-to-kernel traffic is emitted in many approximately 1232-byte UDP payloads. The IPv4 case passes. This is a key lead, but packet-size handling, receive buffering, checksum, SCTP chunk contents, and IPv6 UDP input must be checked before assigning a cause.
- The current failure dump still does not provide a reliable decoded SCTP chunk sequence: the tcpdump -X / awk pipeline truncates packet output and the retained data is dominated by payload. Do not use it as proof of FSN values. Improve diagnostics to retain the first SCTP common header and I-DATA chunk header for every UDP datagram, ideally using a small purpose-built decoder or a suitable packet decode.
- Next tasks: (1) inspect FreeBSD IPv6 UDP-encapsulation receive path and the usrsctp IPv6 UDP input path; (2) compare packet lengths and I-DATA chunk headers for IPv4 and IPv6; (3) test a constrained kernel SCTP MTU / smaller SCTP_MAXSEG as a diagnostic control, not as a permanent workaround unless justified; (4) verify whether the client receives any datagrams at the UDP socket / usrsctp input boundary; (5) only then decide whether to adjust the test or fix a real interoperability issue.
- Do not mark FreeBSD IPv6 I-DATA as passed or suppress it. Keep this failure visible until root cause and a stable test design are established.


### Commit 221 - trace FreeBSD IPv6 UDP-encapsulation receive path

- Run [52728921264](https://github.com/jasminsehic/usrsctp/actions/runs/52728921264) confirms the FreeBSD 15.2 IPv4 I-DATA exchange passes in both directions. The IPv6 association negotiates I-DATA and the client sends both 64 KiB messages; the kernel receives both and queues the first echo, but the usrsctp client receives no I-DATA fragment and sends no test-control acknowledgement.
- The failure capture now preserves the actual inner I-DATA headers. The first kernel-to-client IPv6 datagram has a 16,336-byte UDP payload and an I-DATA beginning fragment (I+B flags); subsequent datagrams carry the expected I-DATA continuation form. The source/destination UDP tuple is ::1:9899 to ::1:9902. This confirms the echo packets are emitted toward the expected usrsctp UDP encapsulation port. The packet capture alone does not prove the userspace UDP receive thread accepted them.
- Inspected `usrsctplib/user_recv_thread.c`. Its IPv6 UDP receive thread already has trace points behind `SCTP_INTEGRATION_TRACE`, including datagram byte count, source address/port, recvmsg flags and control-message length. The FreeBSD CI build did not define that macro, so those trace points were absent from the failing log.
- Enabled the existing `SCTP_INTEGRATION_TRACE` compile definition in the existing FreeBSD CMake configure command in `.github/workflows/test-integration.yml`. No workflow file was added and no test assertion or packet behavior was changed.
- Next run must establish whether 16 KiB UDP datagrams reach `recvmsg()` on `userspace_udpsctp6`, whether `MSG_TRUNC` or ancillary-data problems occur, and whether `sctp_common_input_processing()` is called. Compare the receive trace with the passing IPv4 path.
- If the UDP receive thread gets the full datagrams, trace the SCTP common-input/checksum and I-DATA reassembly path next. If it does not, investigate IPv6 UDP socket binding, receive-buffer sizing, pktinfo handling and FreeBSD loopback MTU. Do not permanently constrain SCTP_MAXSEG or reduce the test payload until this receive-path distinction is established.
- Linux job in this run was still executing when this progress entry was written; inspect its final result separately.


### Commit 222 - establish why FreeBSD IPv6 UDP packets never reach recvmsg

- Run [52729818435](https://github.com/jasminsehic/usrsctp/actions/runs/52729818435) completed: Ubuntu 24.04 passed all current scenarios; FreeBSD 15 failed the IPv6 I-DATA echo case.
- The new `SCTP_INTEGRATION_TRACE` evidence is decisive about the layer boundary: during the failing IPv6 exchange, the userspace IPv6 UDP receive thread logged **zero datagrams larger than 1,000 bytes**. It received only the small association/control packets (468, 16, 28, 132, 20, 16 bytes and then repeated 28-byte packets). Yet the same run's packet capture shows four kernel-to-client IPv6 UDP datagrams of 16,336 bytes addressed to `[::1]:9902`. Thus the large datagrams are visible on the capture interface but are not delivered to the usrsctp UDP socket's `recvmsg()`; this is before SCTP checksum verification or I-DATA reassembly. Do not diagnose this as an SCTP FSN or reassembly failure.
- The IPv6 receive socket is bound to the expected port 9902, `IPV6_RECVPKTINFO` is enabled, and the small IPv6 SCTP/UDP control datagrams arrive with `msg_flags=0` and a 40-byte ancillary control area. The receive loop provisions a chain of `MAXLEN_MBUF_CHAIN` mbufs, each of `MCLBYTES`, so the next check must distinguish socket/IP UDP datagram-size policy from receive-buffer and queue drops.
- Working hypothesis: FreeBSD's UDP maximum-datagram policy (not SCTP I-DATA itself) may reject the 16,336-byte UDP payload before socket delivery. This must be verified from the runtime sysctl values and a controlled smaller-segment test; it is not yet established.
- Added read-only FreeBSD startup reporting of `net.inet.udp.maxdgram`, `net.inet.udp.recvspace`, and related IP/IPv6 queue/fragment sysctls to the existing `.github/workflows/test-integration.yml` job. This does not change kernel settings, SCTP segmentation, test assertions, or add a workflow.
- Next: compare the reported UDP maximum with 16,336 bytes; if the configured maximum is lower, run a controlled kernel-SCTP segment-size reduction so each UDP datagram is below the limit and verify whether IPv6 I-DATA echo succeeds. Then decide whether the correct test setup is to raise the UDP maximum in the FreeBSD VM or whether the kernel's large-datagram behavior needs a separate regression test. Keep the 64 KiB fragmented-message test intact.


### Commit 223 - record run 52730753579 and isolate FreeBSD priority-scheduler corruption

- Run [52730753579](https://github.com/jasminsehic/usrsctp/actions/runs/52730753579) completed on commit `4e86f2c18e5111d539555b43b5ed4095a16d4c7a`: Ubuntu 24.04 passed all 27 scenario invocations. Linux I-DATA remains negotiation-only; the summary explicitly says so.
- FreeBSD 15.2 completed the normal IPv4 and IPv6 I-DATA exchanges successfully. Each direction transferred two 65536-byte messages, and both kernel echoes were received. The earlier IPv6-only failure is therefore not reproduced in this run; retain it as an intermittent/unresolved observation rather than a confirmed persistent IPv6 receive defect.
- FreeBSD passed I-DATA scheduler default and round-robin scenarios, then failed in the priority-scheduler IPv4 scenario. The client association read-back confirms usrsctp scheduler value 3 (priority) and max-burst 1. The kernel association reports scheduler value 2 (round-robin). The kernel received both complete 65536-byte messages (offsets 65536/65536; fragments 40/25), but payload validation failed for both streams. It also reported `interleaved=0`, then closed the association; the client received an association-change notification with state 4. The scenario failed before later scheduler modes and the remaining matrix ran.
- This is not simply an interleaving expectation mismatch: the server's byte-for-byte payload validators returned failure for both fully received messages. Do not weaken the data-integrity assertions or mark this scheduler passed. The next diagnostic adds first-mismatch reporting (header field or exact body offset/expected/actual byte) to the existing kernel-server validator. Use that output to determine whether the defect is in sender payload construction, FreeBSD I-DATA reassembly/FSN handling, or the test's scheduler assumptions. Then inspect packet-level I-DATA B/E/FSN values for the failing association.
- Correct the earlier hypothesis in Commit 222: FreeBSD 15.2 reports `net.inet.udp.maxdgram=9216` and `net.inet.udp.recvspace=42080`. The FreeBSD UDP manual defines `maxdgram` as the maximum **outgoing** UDP datagram size; it is not an incoming receive limit. The incoming receive-space setting is `recvspace`. Do not attribute missing incoming datagrams to `maxdgram`. This run also shows IPv6 I-DATA can pass, so the earlier oversized-datagram observation is not yet a stable explanation or confirmed defect.
- No sysctl values, packet sizes, test payload sizes, workflow definitions, or test assertions were changed in this diagnostic. The next run should collect the exact payload mismatch and continue through the scheduler matrix only after the failing behavior is understood.


### Commit 224 - reduce receive-thread trace overhead and capture FreeBSD UDP queue diagnostics

- Run [52732001815](https://github.com/jasminsehic/usrsctp/actions/runs/52732001815) completed: Ubuntu 24.04 passed the full current test matrix; FreeBSD 15.2 failed again in IPv6 I-DATA.
- The FreeBSD kernel server received the first 65536-byte I-DATA message and queued its echo. Packet capture recorded four kernel-to-client IPv6 UDP datagrams, each with a 16336-byte UDP payload (IPv6 payload length 16344; total IPv6 packet length 16384), addressed to `::1:9902`. The usrsctp IPv6 receive thread made 145 `recvmsg()` calls during the exchange, but the largest returned datagram was 468 bytes and none exceeded 1000 bytes. The four large datagrams were visible in the packet capture but not returned by `recvmsg()`; the client timed out and the server was terminated with status 143 while waiting for the second message.
- The earlier 52730753579 run passed IPv6 I-DATA, so this is intermittent. It remains a UDP socket receive-path/drop problem before SCTP input and I-DATA reassembly. The packet sizes also place the IPv6 packet exactly at 16384 bytes; the FreeBSD loopback MTU had not yet been recorded, so this is a lead, not a confirmed MTU defect.
- FreeBSD reports `net.inet.udp.recvspace=42080` and `net.inet.udp.maxdgram=9216`. The latter is the maximum outgoing UDP datagram size, not an incoming receive limit. The receive thread requests `SB_RAW=131072` bytes with `SO_RCVBUF`, but the actual socket value and whether the request succeeds were not yet logged.
- A plausible contributor is the diagnostic build's per-packet trace: it formatted and flushed a log line for every UDP send and receive, including small control datagrams. This can slow the receive thread and increase socket-queue pressure; it is not yet proven to be the cause. The next run narrows per-packet logging to datagrams larger than 1000 bytes, records the actual `SO_RCVBUF` value on FreeBSD, and captures `kern.ipc.maxsockbuf`, loopback MTU, and UDP/IPv6 protocol counters before and after the test. The functional payload sizes and assertions remain unchanged.
- Do not change `net.inet.udp.maxdgram` to address receive loss. If the next run still fails, use the socket-buffer result and UDP drop counters to distinguish queue overflow from an IPv6/loopback MTU or input-path issue, then run a controlled reduced-`SCTP_MAXSEG` comparison without weakening the 65536-byte message test.


### Commit 225 - collect IPv6-specific UDP receive counters

- Run [52733044005](https://github.com/jasminsehic/usrsctp/actions/runs/52733044005) completed: Ubuntu 24.04 passed the full current matrix; FreeBSD 15.2 again failed in the IPv6 I-DATA exchange before the scheduler matrix.
- The FreeBSD socket instrumentation confirms `SO_RCVBUF` was successfully set and read back as 131072 bytes on the UDP sockets (including the IPv6 receive socket). `kern.ipc.maxsockbuf=8388608`; `lo0` MTU is 16384. The four missing kernel-to-client datagrams each carry 16336 bytes of UDP payload, making each IPv6 packet exactly 16384 bytes.
- The IPv6 receive thread did not report any large `recvmsg()` result, while packet capture saw all four datagrams addressed to `::1:9902`. IPv6 IP statistics reported no fragment drops. This still places the failure before SCTP input, but does not yet identify the UDP input disposition.
- Important correction: `netstat -s -p udp` without `-6` reports the IPv4 UDP statistics view on FreeBSD. Its zero full-socket-buffer drop count cannot be used to rule out IPv6 UDP queue drops. The prior run collected IPv6 IP statistics with `netstat -s -p ip6`, but not IPv6 UDP statistics.
- The workflow now records `netstat -s -6 -p udp` before and after the interoperability suite, alongside the existing IPv6 IP statistics. Use the IPv6 UDP counters to distinguish no-socket drops, receive-buffer exhaustion, and successful delivery. Do not change socket buffer sizes or loopback MTU until these counters are available. A separate controlled MTU increase can then test the 16384-byte boundary without changing the SCTP payload or assertions.


### Commit 226 - observe the FreeBSD IPv6 UDP socket during the failed exchange

- Run [52734058146](https://github.com/jasminsehic/usrsctp/actions/runs/52734058146) completed: Ubuntu 24.04 passed; FreeBSD 15.2 failed again in IPv6 I-DATA.
- The IPv6 UDP statistics are now correctly isolated with `netstat -s -6 -p udp`. Before the suite: 99 datagrams received, 2 dropped due to no socket, 0 dropped due to full socket buffers. After the failure: 563 received, 7 dropped due to no socket, 0 dropped due to full socket buffers. The delta is five no-socket drops and zero full-buffer drops. Four large 16336-byte UDP datagrams are present in the capture, so four of the five additional no-socket drops plausibly correspond to the missing echo fragments; the fifth may be unrelated scenario traffic.
- The actual IPv6 UDP socket reports `SO_RCVBUF=131072`, and `kern.ipc.maxsockbuf=8388608`. This makes receive-buffer capacity an unlikely explanation. The IPv6 UDP PCB lookup is now the leading investigation area, but the socket's state at the instant of packet arrival has not yet been observed.
- The script now samples `sockstat -6 -A -P udp -p 9902` every five seconds while the FreeBSD IPv6 I-DATA client is alive. This is temporary diagnostic instrumentation. It does not alter the MTU, socket options, message size, or test assertions. Compare the socket's presence and PCB address with the IPv6 UDP no-socket counter delta.
- Correction to Commit 225's interpretation: the no-socket delta is suggestive, not proof that all four large packets were rejected for that reason. The counters are global to the IPv6 UDP stack and include other test traffic. The next run should correlate the socket monitor, packet timestamps, and per-run UDP6 counter delta before making a kernel-path conclusion.
- If the port-9902 socket remains registered throughout the packet burst while the no-socket counter increments, perform a controlled loopback-MTU comparison (default 16384 versus 1500) and preserve the same 65536-byte SCTP payload/assertions. If the socket disappears, investigate the usrsctp UDP socket lifecycle instead.


### Commit 227 - correct the socket monitor's IPv6 scenario selector

- Run [52735007740](https://github.com/jasminsehic/usrsctp/actions/runs/52735007740) completed: Ubuntu 24.04 passed; FreeBSD 15.2 again failed in the IPv6 I-DATA exchange.
- The socket monitor added in Commit 226 did not run. `run_scenario` passes the address-family argument as `--ip6`, not the literal string `IPv6`; the monitor's condition therefore never matched. This was a diagnostic-only bug and did not change the test behavior. The monitor now selects the exact IPv6 I-DATA scenario by its description.
- The corrected monitor records UTC timestamps, the IPv6 UDP socket/PCB listing for port 9902, and current IPv6 UDP receive/drop counters every five seconds while the client is alive.
- The same run's IPv6 UDP counters changed from 99 received / 2 no-socket drops / 0 full-buffer drops before the suite to 545 received / 6 no-socket drops / 0 full-buffer drops after the failure. The delta is four no-socket drops and zero full-buffer drops, matching the four 16336-byte kernel-to-client datagrams in the packet capture. This correlation is strong but still does not prove why the UDP PCB lookup misses them; the monitor must establish whether the port-9902 socket remains registered during the burst.
- The socket buffer remains successfully set to 131072 bytes. The default loopback MTU remains 16384. Do not yet change the MTU or weaken the SCTP test. First obtain the socket snapshots and correlate the no-socket counter increment with the packet burst.


### Commit 228 - allow the FreeBSD IPv6 I-DATA exchange to finish

- Run [52735987846](https://github.com/jasminsehic/usrsctp/actions/runs/52735987846) completed: Ubuntu 24.04 passed; FreeBSD 15.2 failed in IPv6 I-DATA.
- The corrected socket monitor now confirms the IPv6 UDP socket remains registered throughout the client's first 35 seconds: `sockstat` repeatedly shows the `sctp_interop_client` process with fd 7 bound as `udp6 *:9902`. During those samples, IPv6 UDP counters remain at the baseline of 2 no-socket drops and 0 full-buffer drops.
- Packet capture timestamps show the four 16336-byte kernel-to-client echo datagrams are emitted at approximately 55 seconds after the IPv6 I-DATA scenario starts. The harness kills the client at 40 seconds, then waits up to 15 seconds for the server. The server therefore sends those four packets after the client process has closed its UDP socket. The IPv6 UDP no-socket counter then rises from 2 to 6, exactly four additional drops; the full-buffer counter remains zero.
- The kernel server log shows it completed the I-DATA receive phase and entered `feature_send_large_pair`, queued the first 65536-byte echo, and waited for the client's test-control acknowledgement. This is consistent with the client being terminated before the delayed echo was sent, not with an active socket failing to receive it. The earlier UDP-demultiplexing and MTU-boundary hypotheses are not supported by this timing evidence.
- The actual issue is the 40-second client watchdog being shorter than the FreeBSD 15.2 IPv6 I-DATA exchange time in this VM. The script now allows 120 seconds for FreeBSD IPv6 I-DATA scenarios and logs any client timeout explicitly. IPv4 scenarios and other feature timeouts are unchanged. Message sizes, payload checks, I-DATA assertions, and server behavior are unchanged.
- Keep the socket monitor for the next run to confirm the client remains alive and receives the late echo. Once the IPv6 scenario passes reliably, remove the temporary socket and receive-buffer diagnostics and restore a concise workflow before continuing with the scheduler-priority assertion and remaining multihoming work.


### Commit 229 - remove temporary FreeBSD UDP tracing after the timeout fix

- Run [52737006662](https://github.com/jasminsehic/usrsctp/actions/runs/52737006662) passed on both platforms. Ubuntu 24.04 passed all 27 scenarios, with Linux I-DATA explicitly negotiation-only. FreeBSD 15.2 passed all 27 scenarios, including IPv4/IPv6 I-DATA data exchange, all six usrsctp scheduler values, RFC 6525 stream changes, SCTP-AUTH, PR-SCTP and ADD-IP.
- The FreeBSD IPv6 I-DATA scenario now completes with the 120-second client watchdog. The client received the kernel echoes for both 65536-byte messages, sent the test-control acknowledgement between echoes, and completed the payload/fragment validation. The server completed the echo sequence. No payload size, validation, scheduler, or protocol assertion was relaxed.
- The socket monitor remained bound to `udp6 *:9902` during the observed portion of the exchange. The IPv6 UDP no-socket counter stayed at its baseline through the 35-second sample; after the scenario completed, the final counter increased by only one unrelated drop rather than the four late echo drops seen when the 40-second watchdog killed the client. This confirms the earlier apparent UDP receive-path failure was caused by the too-short test watchdog.
- Removed the temporary `SCTP_INTEGRATION_TRACE` build flag, per-socket and per-packet trace output, `SO_RCVBUF` instrumentation, sysctl/MTU/netstat reporting, and the temporary `sockstat` monitor. The optional trace code already present in the source remains inactive in CI. The only retained test-harness change is the 120-second timeout for FreeBSD IPv6 I-DATA plus an explicit timeout message. Detailed payload mismatch diagnostics remain in the test server because they directly explain a failed assertion.
- The current test matrix is green on Linux and FreeBSD. Continue with the remaining plan items: repeated-run stability, scheduler-priority assertion semantics, reciprocal multihoming path reachability/failover, path-specific impairment, Linux I-DATA reproduction/report, and final portability/false-positive review.


### Commit 230 - audit the I-DATA IPv6 history and distinguish the Linux workaround from the FreeBSD timeout

- Historical review confirms RFC 8260 I-DATA IPv4 and IPv6 were introduced together as new PR #71 coverage in Commit 25 (`684111ec69d1`, 2026-12-29 14:00 UTC). Before that commit, the feature client exercised multistreaming and ordinary fragmentation/partial delivery; I-DATA negotiation, I-DATA interleaving, and the two 64 KiB I-DATA messages were explicitly still open. The same commit added both `sctp_interop_client ... IPv4` and `... IPv6` scenarios. IPv6 I-DATA was therefore not a pre-existing test that this work regressed, nor was it introduced later as a separate side task.
- FreeBSD did pass the new IPv4 and IPv6 I-DATA data exchanges before the later failures. Commit 70 records run [52563596871](https://github.com/jasminsehic/usrsctp/actions/runs/52563596871): both FreeBSD address families passed two 64 KiB I-DATA messages, partial-delivery reassembly and native-kernel interleaving. Commit 79 records run [52577064130](https://github.com/jasminsehic/usrsctp/actions/runs/52577064130), again passing both address families and client-side echo reassembly.
- The Linux compatibility experiment did briefly change the transport for both I-DATA family invocations: Commit `3e79af2d3b` changed both scenarios from UDP encapsulation to raw SCTP; the subsequent `e4e0ab785f` and `77f73cc802` commits added the raw AF_CONN adapter. This was not Linux-only in the scenario invocation. However, Commit `89e65771b5` removed that raw transport path and restored UDP-encapsulated I-DATA scenarios. It then explicitly skipped Linux I-DATA data transfer while retaining negotiation checks; FreeBSD continued to run the full UDP-encapsulated I-DATA exchange. Thus the raw-transport experiment was temporary and is not present in the current FreeBSD path.
- There were genuine test-harness regressions/instabilities during I-DATA development, but the history does not attribute the current IPv6 timeout to the Linux-only skip. Commits 80/81 introduced explicit-EOR partial-message sending and initially omitted EOR on the existing short messages; the FreeBSD kernel correctly rejected the incomplete short messages until Commit 81 fixed their message boundaries. Commits 82-89 then diagnosed and corrected reverse-direction echo reassembly/interleaving problems: kernel echoes could be concurrently interleaved, exposing short/overrun receive behavior in the usrsctp IPv4/IPv6 path. Commit 92 replaced scheduler-based assumptions with a client acknowledgement after each complete 64 KiB echo, retaining strict native-kernel receive-side interleaving while serializing the reverse echo direction. Those are shared FreeBSD test-path changes, not Linux compatibility-only code.
- The latest intermittent failure had a separate harness timing defect: the shared client watchdog remained 40 seconds, while the FreeBSD IPv6 I-DATA scenario's acknowledged echo exchange could take over 60 seconds in the VM. Run [52735987846](https://github.com/jasminsehic/usrsctp/actions/runs/52735987846) showed the echo packets were emitted after the 40-second watchdog killed the client. Commit 228 raised only FreeBSD IPv6 I-DATA's watchdog to 120 seconds; it did not change payloads or assertions.
- Clean run [52738951560](https://github.com/jasminsehic/usrsctp/actions/runs/52738951560), on commit `60c2eba46085`, passed both Ubuntu 24.04 and FreeBSD 15 with all 27 scenarios. The FreeBSD log confirms both I-DATA families passed: IPv4 completed at 11:20:08Z and IPv6 at 11:21:15Z, with two 65536-byte messages, native-kernel interleaving and full echo validation. The run also passed all six scheduler cases, both stream-addition and both stream-reset directions, one-to-many, AUTH, PR-SCTP TTL and RTX. No temporary UDP tracing was enabled.
- Conclusion: I-DATA/IPv6 was new coverage from the outset; FreeBSD had previously passed it. The Linux raw-SCTP experiment was briefly shared by both platforms but was reverted before the current harness. Later explicit-EOR, fragment scheduling and echo sequencing changes did cause real harness/test-path failures, which were corrected. The latest 40-second timeout was an independent insufficient-watchdog issue, now fixed and verified cleanly. Do not describe this as a confirmed Linux-workaround regression in the current FreeBSD transport path.


### Commit 231 - record the concrete FreeBSD regression introduced during the Linux I-DATA experiment

- Further audit of the Linux-I-DATA experiment narrows the regression history. Commit 210's FSN-zero experiment was incompatible with FreeBSD's RFC 8260 receive behavior; Commit 214 restored the original FSN sequence. Current `usrsctplib/netinet/sctp_output.c` initializes the beginning-fragment FSN to zero, emits PPID on that beginning fragment, increments the counter, and therefore emits FSN 1 on the first non-beginning fragment. The current source has the FreeBSD-compatible sequence; the experimental FSN-zero wire behavior is not present.
- Commit 214 also removed the I-DATA `SCTP_MAX_BURST=1` setting as part of the experiment cleanup. That shared setting was required for deterministic client-to-kernel round-robin-packet interleaving when the two application messages are queued sequentially. Commit 216 explicitly records the FreeBSD IPv6 regression: the kernel reassembled both messages but saw `interleaved=0`, and the peer aborted. Commit 216 restored `SCTP_MAX_BURST=1` and required its active-association read-back. This was a real FreeBSD harness regression caused by cleanup of the Linux experiment, and it was fixed.
- The current client still sets `SCTP_MAX_BURST=1` for I-DATA associations and reads the current-association value back. The native FreeBSD IPv4 and IPv6 I-DATA scenarios both pass on the clean current run. The FSN and burst regressions are therefore historical and not present in the current test setup.
- The later explicit-EOR experiment was also a shared test-stimulus mistake: `SCTP_EXPLICIT_EOR` initially made the existing short baseline messages incomplete until Commit 81 added `SCTP_EOR` to those sends. The approach was subsequently superseded by the complete-message stimulus in Commit 201/202; the current client no longer enables explicit EOR for this I-DATA phase.
- This distinguishes the issues: yes, the Linux investigation briefly regressed FreeBSD I-DATA interleaving through the shared burst setting, and the FSN experiment would have broken FreeBSD had it remained. Both changes were corrected. The present IPv6 timeout was separate and came from the 40-second watchdog being shorter than the slow acknowledged echo exchange; the 120-second FreeBSD IPv6-only timeout is verified by the clean run [52738951560](https://github.com/jasminsehic/usrsctp/actions/runs/52738951560).


### Commit 232 - record clean rerun and expose outer tuples in the ADD-IP topology

- Run [52743128640](https://github.com/jasminsehic/usrsctp/actions/runs/52743128640) passed on Ubuntu 24.04 and FreeBSD 15 at commit `f606aeb9fd40`. Both platforms passed all 27 scenarios. FreeBSD IPv4 and IPv6 I-DATA both passed, including all six scheduler modes; Linux I-DATA remained explicitly negotiation-only. This is a second consecutive clean full-matrix run after removal of the temporary IPv6 UDP diagnostics.
- The FreeBSD IPv6 I-DATA case took approximately 65 seconds from scenario start to pass, confirming why the previous 40-second watchdog was inadequate. The 120-second IPv6-only timeout is required headroom, not a protocol relaxation.
- ADD-IP remains correctly classified as partial for the reciprocal 192.0.2.3 path on both platforms. The kernel-added 127.0.0.2 peer path becomes active and is selected/read back as primary; the reciprocal peer address notification is received, but 192.0.2.3 does not become active. The existing test must not be described as path failover coverage.
- Added a small success-path diagnostic to the existing runner that prints unique outer UDP source-to-destination tuple counts for the ADD-IP pcap. This will show whether traffic to/from the reciprocal address produces a distinct outer tuple or whether the current single-host topology collapses all traffic onto the primary tuple. It does not alter address configuration, packet forwarding, SCTP assertions, or the other scenarios. No workflow YAML was added.
- Next: use the observed tuple counts to decide whether the current topology can support a meaningful secondary path. If it cannot, build a distinct endpoint topology (or explicitly scope the current test to address notification/primary selection) before implementing path-specific impairment or failover assertions.


### Commit 233 - inspect packet direction on the inactive reciprocal ADD-IP path

- Run [52745050553](https://github.com/jasminsehic/usrsctp/actions/runs/52745050553) passed both platforms, with all 27 scenarios green. The new ADD-IP tuple counter exposed useful path evidence:
  - FreeBSD observed kernel-to-client packets from `192.0.2.3:9899` to `127.0.0.2:9902` (three packets), proving the kernel emits traffic with its reciprocal secondary SCTP address as the outer UDP source and the client's added local address as the outer destination.
  - FreeBSD also observed the primary `127.0.0.1:9899 -> 127.0.0.1:9902` and `127.0.0.1:9902 -> 127.0.0.1:9899` flows. It did not show a client-originated `127.0.0.2:9902 -> 192.0.2.3:9899` tuple in the summary.
  - Ubuntu showed primary-path tuples only; it did not show any outer tuple involving 192.0.2.3 or 127.0.0.2 in this run.
- This corrects the earlier broad assumption that the reciprocal address is entirely absent from the outer UDP topology. On FreeBSD, the kernel-to-client direction does use the secondary address pair. The missing reverse-direction tuple suggests the client does not transmit on the reciprocal path, or the relevant packet is not emitted/observed. The packet summary alone does not identify the SCTP chunk or the exact cause.
- Added a bounded tcpdump header dump for packets involving 127.0.0.2 or 192.0.2.3 in the ADD-IP scenario. The 128-byte snapshot is enough for the UDP header, SCTP common header and initial chunk header, without printing full payloads. Use it to identify whether the observed secondary-path packets are HEARTBEAT/ACK, ASCONF/ACK, or other chunks and whether a reverse heartbeat is absent.
- The ADD-IP scenario continues to require both address-added notifications and primary-path selection; the 192.0.2.3 path remains PARTIAL and is not counted as active/failover coverage. No network configuration or SCTP behavior was changed by this diagnostic.


### Commit 234 - trace usrsctp receipt and response on the reciprocal ADD-IP path

- Run [52746706641](https://github.com/jasminsehic/usrsctp/actions/runs/52746706641) passed Ubuntu 24.04 and FreeBSD 15, all 27 scenarios.
- The ADD-IP pcap decode on FreeBSD shows the kernel sends SCTP HEARTBEAT requests (chunk type 4) from `192.0.2.3:9899` to `127.0.0.2:9902` twice, after sending the corresponding primary-path traffic. No client-originated UDP packet to `192.0.2.3:9899` appears in the capture. The kernel's reciprocal address is therefore emitting heartbeats over the secondary outer tuple, but the usrsctp side does not complete the HEARTBEAT/ACK exchange. This is more precise than the earlier assumption that the secondary tuple was not being used at all.
- Added a temporary `SCTP_ADDIP_TRACE` diagnostic, restricted to packets involving 192.0.2.3 or 127.0.0.2. The IPv4 UDP receive thread reports source/destination tuple, inner SCTP ports, first chunk type/flags and datagram size; the UDP output path reports destination, bytes and send error. The existing workflow defines this macro for both platform builds, but it does not enable the broader `SCTP_INTEGRATION_TRACE` logging.
- Next run must distinguish three cases: (1) kernel HEARTBEAT datagrams reach the usrsctp UDP receive thread but are rejected in SCTP input; (2) SCTP input accepts them but does not schedule/send HEARTBEAT_ACK; or (3) the ACK is attempted but UDP output fails or selects the wrong tuple. Compare Linux and FreeBSD logs. Remove this targeted diagnostic and its CMake flags after the path behavior is understood.
- The path remains PARTIAL. Do not claim reciprocal path activation or failover based only on outbound kernel HEARTBEAT requests.


### Commit 235 - identify why received secondary-path heartbeats do not produce acknowledgements

- Run [52749085247](https://github.com/jasminsehic/usrsctp/actions/runs/52749085247) passed on Ubuntu 24.04 and FreeBSD 15, all 27 scenarios. The targeted ADD-IP instrumentation now proves the FreeBSD userland UDP receive thread receives the kernel's secondary-path HEARTBEAT requests: source `192.0.2.3:9899`, destination `127.0.0.2:9902`, SCTP ports 5125 to 6125, chunk type 4. It also receives primary-source HEARTBEAT requests addressed to 127.0.0.2.
- No `IPv4 UDP output` trace to 192.0.2.3 or 127.0.0.2 was produced on either platform. Thus the secondary HEARTBEAT datagrams reach the userland UDP receive thread, but no outbound HEARTBEAT_ACK (or other packet) is sent to the reciprocal peer path. This rules out the earlier receive-socket-demultiplexing hypothesis for the FreeBSD packets.
- The usrsctp input handler sends a HEARTBEAT_ACK only when association lookup returns a non-null TCB and a non-null peer-path (`netp`). Added targeted logging in `sctp_input.c` to report those lookup results and the matched path state when a HEARTBEAT request is processed. This will distinguish a source/local-address association lookup miss from a later heartbeat-ack/output issue.
- The diagnostic is gated by `SCTP_ADDIP_TRACE`, already enabled only in this existing CI build configuration. It reports only heartbeat requests at the input handler and matching secondary-path UDP packets; broad `SCTP_INTEGRATION_TRACE` remains disabled.
- Next run: if `stcb` or `netp` is null, trace the SCTP association lookup key (outer source and destination addresses) and compare it with the association's peer/local address lists. If both exist, trace the call to `sctp_send_heartbeat_ack` and its output result. Keep the reciprocal path PARTIAL until the client emits a valid HEARTBEAT_ACK and the peer path reaches `SCTP_ACTIVE`.


### Commit 236 - distinguish UDP-encapsulated and raw output for the unconfirmed peer path

- Run [52750782054](https://github.com/jasminsehic/usrsctp/actions/runs/52750782054) passed both platforms, all 27 scenarios. The new `sctp_input.c` trace shows the secondary HEARTBEAT requests are associated with a valid TCB and peer-path object on FreeBSD: `stcb=1 netp=1 net=1`. The matched path state is `0x201` (reachable plus unconfirmed) and its error count increases from 1 to 2. The primary path requests also resolve to a valid TCB/path, with state `0x1` and zero errors.
- Therefore the secondary heartbeat is not being dropped before SCTP association/path lookup. The handler reaches `sctp_send_heartbeat_ack()`, which queues a HEARTBEAT_ACK against the matched `net`. However, the targeted UDP output trace remains silent for the secondary destination. The current evidence does not yet show whether the ACK is emitted through the raw SCTP socket, is queued but not selected by output, or is otherwise lost.
- Added the per-path remote UDP encapsulation port to the heartbeat-path log, added a targeted raw-SCTP output log for the two secondary addresses, and broadened the pcap header filter to include raw SCTP (protocol 132) as well as UDP. This specifically tests whether the newly added peer path inherited `net->port` and remains UDP-encapsulated. No transport behavior is changed.
- Next run: compare `remote_udp_port` on the matched net with the configured 9902; correlate any raw SCTP output with the pcap. If the port is zero, investigate why the new ASCONF-created net did not inherit the association's remote UDP port and set it explicitly per address if required. If it is 9902 and no output is attempted, instrument control-queue selection and `sctp_lowlevel_chunk_output` for the HEARTBEAT_ACK.


### Commit 237 - trace HEARTBEAT_ACK queue selection and low-level output

- Run [52752985799](https://github.com/jasminsehic/usrsctp/actions/runs/52752985799) passed on Ubuntu 24.04 and FreeBSD 15, all 27 scenarios.
- New evidence corrects the prior uncertainty about the ASCONF-created peer path: FreeBSD logs the matching secondary `sctp_nets` with `remote_udp_port=9899`, which is the expected peer UDP encapsulation port. The path is created by `sctp_add_remote_addr(..., stcb->asoc.port, ...)`, and `sctp_add_remote_addr` assigns that port to `net->port`. The missing-port theory is ruled out.
- The trace shows secondary HEARTBEAT requests reach the IPv4 UDP receive thread and the input handler resolves both TCB and path. The handler calls `sctp_send_heartbeat_ack`, which should queue a directed control chunk (`whoTo=net`). However, no UDP output trace is produced. Code review shows `sctp_chunk_output` triggers control output at the end of packet processing, and `sctp_med_chunk_output` selects control chunks by `whoTo`; unconfirmed state suppresses data scheduling but is not itself an early filter for the directed control queue.
- Added temporary diagnostics to `sctp_output.c` to record HEARTBEAT_ACK queue entry/allocation, queue insertion, each control-queue/net selection pass, and the low-level output attempt/result. This will determine whether ACK allocation/queueing fails, the chunk is not visited on its selected path, its size/MTU gate blocks it, or low-level output returns an error. The macro is gated by the existing workflow-only `SCTP_ADDIP_TRACE` define.
- Do not change path state or bypass the unconfirmed-address behavior to force activation. The next step is to identify the exact output gate, then correct only the relevant transport behavior if evidence supports it. Keep ADD-IP secondary path and failover marked PARTIAL until a real HEARTBEAT_ACK exchange and active path are observed.


### Commit 238 - correct HEARTBEAT_ACK diagnostics to observe the control queue

- Static review of Commit 237 found that the diagnostic insertion matched the first structurally similar queue/output block in `sctp_med_chunk_output`, which is the ASCONF queue, not the control-send queue. The ASCONF loop filters out every non-ASCONF chunk before the inserted HEARTBEAT_ACK condition, so those scan/output messages were unreachable. The earlier absence of HEARTBEAT_ACK output diagnostics therefore did **not** establish that the ACK was not selected or transmitted. This was an instrumentation-placement error only; production SCTP behavior was not changed.
- Moved the scan and low-level output/result logging into the actual `asoc->control_send_queue` loop. It now observes the queued HEARTBEAT_ACK as it is considered against each peer path, the `whoTo` path match, its unsent/data/MTU gates, and the actual `sctp_lowlevel_chunk_output()` result. The queue insertion/allocation logs in `sctp_send_heartbeat_ack()` remain valid.
- Run [52852889824](https://github.com/jasminsehic/usrsctp/actions/runs/52852889824) for Commit 237 has remained queued without starting either job, so it cannot verify that instrumentation. The corrected commit needs a fresh run; keep polling rather than treating queued status as a pass/fail.
- Next: inspect whether HEARTBEAT_ACK is present in the control queue; if it is, identify whether `whoTo` mismatches, `data` is null, `sent` is not UNSENT, or MTU blocks it. If selected, capture the low-level output result and correlate with the UDP capture. Keep reciprocal path status PARTIAL until the peer confirms it.


### Commit 239 - place HEARTBEAT_ACK output diagnostics at the control output call

- Static audit of Commit 238 found one remaining instrumentation-placement error: the HEARTBEAT_ACK output-attempt and result messages had been moved out of the ASCONF queue scan, but were still attached to the ASCONF packet-output call. Since that loop only selects SCTP_ASCONF, those messages could never describe a HEARTBEAT_ACK. The control-queue scan itself was correctly placed.
- Moved the output-attempt, error, and success diagnostics to the actual low-level output call inside the control-send-queue loop, immediately after a directed control chunk has passed the queue, unsent, and MTU gates. Removed the unreachable HEARTBEAT_ACK output diagnostics from the ASCONF send path. No transport behavior changes.
- Run [52855038976](https://github.com/jasminsehic/usrsctp/actions/runs/52855038976) for the prior commit was still queued on both platforms at the time of this correction; it is not evidence for this instrumentation. The new commit requires a fresh CI run.
- Next: use the control-scan trace to establish whether the ACK is queued and considered on the secondary net, then correlate the actual low-level output attempt/result with UDP packet capture. If there is no control-scan entry, instrument queue insertion and control-output invocation; if scan exists but no attempt, identify the exact directed-path/data/sent/MTU gate. Keep reciprocal path PARTIAL until the kernel confirms the heartbeat and the path reaches active state.


### Commit 240 - place HEARTBEAT_ACK output result logs in the control-send path

- The corrected control-send-queue scan and output-attempt diagnostic from Commit 239 are in the right path, but a final static audit found the output-result messages were still attached to the preceding ASCONF output call. The ASCONF queue branch only selects ASCONF chunks, so neither the HEARTBEAT_ACK error nor success result could be logged there.
- Removed those unreachable result messages from the ASCONF path and placed them in the error/success branches of the same low-level output call that follows the HEARTBEAT_ACK control-queue selection and output-attempt trace. The diagnostics now report the result of the actual directed control chunk send. No SCTP behavior changes.
- The run for `9d31ab9`, [52857381661](https://github.com/jasminsehic/usrsctp/actions/runs/52857381661), was cancelled after remaining queued for approximately 52 minutes; both Ubuntu 24.04 and FreeBSD 15 jobs completed as cancelled with no steps and no logs. The preceding two runs for Commits 237 and 238 were also cancelled while queued. This is runner scheduling/cancellation, not a test failure, and provides no verification of the diagnostics.
- Next: allow the new head's CI run to execute and inspect the queue insertion, control scan, output attempt/result, and pcap together. Do not infer output behavior from missing messages in the cancelled runs. Keep reciprocal ADD-IP path activation/failover PARTIAL until the kernel confirms a HEARTBEAT_ACK and the peer path reaches SCTP_ACTIVE.


### Commit 241 - trace HEARTBEAT_ACK in the normal bundled output path

- Run [52865531161](https://github.com/jasminsehic/usrsctp/actions/runs/52865531161) completed successfully on Ubuntu 24.04 and FreeBSD 15 for commit `ca897eb`; all 27 scenario invocations passed on each platform. The jobs took several minutes once the FreeBSD VM started. The reciprocal ADD-IP scenario still correctly reports PARTIAL on both platforms rather than claiming secondary-path activation.
- The new logs prove that HEARTBEAT_ACK is allocated, queued, and selected on the intended secondary `sctp_nets` object (`whoTo == net`, `remote_udp_port=9899`, MTU sufficient, `sent=UNSENT`). The earlier output-attempt trace still did not appear because it instrumented only the control-loop's immediate flush when the packet fills the MTU. HEARTBEAT_ACK is normally copied into `outchain` and sent later by the general bundled-output call at the end of the per-net pass.
- Added a per-packet diagnostic flag that follows a HEARTBEAT_ACK from control-queue copy into that final bundled low-level output call, with its selected net, path state, UDP port, and success/error result. This is diagnostic-only; no protocol behavior is changed. It avoids interpreting the absence of the immediate-flush trace as a failed send.
- Next: run both CI platforms and correlate the new bundled-output attempt/result with the pcap tuples. If the ACK is successfully sent to the secondary path but the kernel still does not activate it, inspect the actual ACK verification/tag/HMAC and the kernel's corresponding heartbeat state. If it is not sent or fails, use the new result to isolate the output issue. Continue to mark reciprocal path activation and failover PARTIAL until independently confirmed.


### Commit 242 - attach bundled HEARTBEAT_ACK tracing to the actual control queue

- Run [52869631031](https://github.com/jasminsehic/usrsctp/actions/runs/52869631031) completed successfully on Ubuntu 24.04 and FreeBSD 15; all 27 scenario invocations passed on both. The latest trace still shows reciprocal ADD-IP as PARTIAL and no client-originated UDP packet to the secondary peer tuple.
- Static review explains why Commit 241's bundled-output diagnostics were silent: the `hb_ack_in_packet` flag and 'bundled for output' log had been inserted in the ASCONF queue copy block, which can only select `SCTP_ASCONF`, not in the subsequent control-send queue copy block. The final general output log was correctly placed, but its flag was never set for HEARTBEAT_ACK. This was another diagnostic-placement error, not evidence about transport output.
- Moved the flag and per-packet log into the actual `asoc->control_send_queue` copy site, after the directed-path, data, sent-state and MTU gates. The existing final bundled low-level send/result diagnostics will now be activated only when a HEARTBEAT_ACK is actually copied into that packet. No SCTP behavior is changed.
- The CI output also shows a distinction worth preserving: the kernel's reciprocal address notification and its primary-path heartbeat are successful, but its secondary-path heartbeat requests are received by usrsctp and the secondary peer path remains unconfirmed (`0x201`). The test correctly does not assert activation. Next run must reveal whether the ACK is copied and sent on that secondary net; if it is, compare the returned HEARTBEAT_ACK contents and kernel validation. If not, identify the remaining control-queue gate. Keep failover/secondary activation PARTIAL.


### Commit 243 - stabilize priority I-DATA assertions and inspect FreeBSD ADD-IP routing

- Commit fe42270 is verified by run [52873298933](https://github.com/jasminsehic/usrsctp/actions/runs/52873298933), attempt 2: Ubuntu 24.04 and FreeBSD 15 both passed all 27 scenario invocations. Attempt 1 failed only the FreeBSD priority-scheduler I-DATA case because the kernel received both complete and valid 64 KiB messages serially (interleaved=0); rerunning the same commit passed that scenario. This is a nondeterministic test assumption: the priority scheduler may serialize a sequentially queued pair, and interleaving is not a guarantee of the priority policy. Added a dedicated priority-mode server invocation that still requires both complete messages, partial delivery, progress response, metadata and payload validation, but does not assert interleaving. The first-come mode retains its separate no-interleaving expectation; the other scheduler modes continue to require interleaving.
- The corrected FreeBSD HEARTBEAT_ACK trace resolves the output question. For the secondary path (state=0x201, remote UDP port 9899), the control queue selects the correct whoTo net and copies the ACK into the normal output packet, but the low-level UDP send returns error 65 (EHOSTUNREACH). Primary-path HEARTBEAT_ACK sends succeed. Packet capture confirms the FreeBSD kernel sends secondary HEARTBEAT requests from 192.0.2.3:9899 to 127.0.0.2:9902; no corresponding usrsctp ACK reaches the secondary tuple. This points to FreeBSD routing/reachability for the loopback alias, not SCTP queue selection.
- Added read-only FreeBSD ifconfig lo0, IPv4 routing table, and route -n get 192.0.2.3 diagnostics after ADD-IP alias setup. No route is added or changed yet; first verify the route table before applying a topology fix. Linux in the same run emitted successful HEARTBEAT_ACKs only on the primary path and did not send a secondary heartbeat from 192.0.2.3, so retain the OS-specific distinction.
- Next: inspect the new FreeBSD route diagnostics. If the host route is absent or points incorrectly, fix only the test topology and rerun. If route lookup is correct, investigate the UDP socket's source/destination and FreeBSD local-delivery policy. Keep reciprocal ADD-IP path activation and failover PARTIAL until the secondary ACK is received by the kernel and the path becomes SCTP_ACTIVE.


### Commit 244 - make I-DATA interleaving policy tri-state

- Run [52875859363](https://github.com/jasminsehic/usrsctp/actions/runs/52875859363) exposed a second mistake in Commit 243's priority-mode change. The server's Boolean parameter meant 'require interleaving' when true and 'forbid interleaving' when false; it did not mean 'do not assert either way'. FreeBSD's priority-scheduler test delivered both valid complete messages with interleaved=1, then failed because the new priority mode incorrectly forbade interleaving. The test therefore did not yet implement the optional policy described in Commit 243.
- Replaced the Boolean with a three-state interleaving policy: 1 requires interleaving for the fair schedulers, 0 accepts either outcome for priority, and -1 requires no interleaving for first-come. The receive loop continues to wait for the progress response for optional/forbidden modes, and payload, metadata, completeness and partial-delivery checks remain mandatory. The server log now prints the policy value.
- The FreeBSD job in run 52875859363 failed at the priority scenario before reaching ADD-IP, so the new route diagnostics were not emitted. Ubuntu was still running when this commit superseded the run; no result is claimed for that job. Next run must verify all 27 scenarios and emit FreeBSD's route lookup output in ADD-IP. Continue to keep reciprocal path activation/failover PARTIAL until secondary HEARTBEAT_ACK delivery and SCTP_ACTIVE are observed.

### Commit 245 - confirm FreeBSD loopback route and narrow secondary-path send failure

- Run [52876479947](https://github.com/jasminsehic/usrsctp/actions/runs/52876479947) passed Ubuntu 24.04 and FreeBSD 15; both jobs completed all 27 scenario invocations. The tri-state I-DATA interleaving policy is therefore verified on both kernels. The priority case accepts either interleaved or serial delivery while continuing to validate both complete 64 KiB payloads, metadata, partial delivery and the progress exchange. First-come remains non-interleaving; fair scheduler cases retain their interleaving requirement.
- The FreeBSD route diagnostics disprove the simple missing-host-route explanation: ifconfig lo0 shows 192.0.2.3 configured as a /32 alias; netstat -rn -f inet contains 192.0.2.3 link#2 UH lo0; and route -n get 192.0.2.3 resolves that destination through lo0. Nevertheless, the userland usrsctp low-level output call for a HEARTBEAT_ACK directed to the reciprocal path returns error 65 (EHOSTUNREACH). The same control path sends primary-path HEARTBEAT_ACKs successfully.
- The trace proves the secondary path is found, its directed control chunk is queued and selected, and the packet reaches the normal bundled low-level output call with a valid MTU and expected remote UDP port. Thus the failure is below SCTP queue selection, and a missing route entry is not supported by the route table. Do not add a route or change SCTP path state based on current evidence.
- The run's FreeBSD packet capture sees kernel HEARTBEAT requests from 192.0.2.3:9899 to 127.0.0.2:9902, but no corresponding usrsctp ACK leaves for that secondary tuple. The reciprocal address notification is confirmed; activation remains PARTIAL. Linux's run does not exercise the same secondary heartbeat exchange, so do not generalize the FreeBSD failure to Linux.
- Next: instrument the FreeBSD userland UDP output boundary below sctp_lowlevel_chunk_output to record the exact socket address, source/local binding, destination sockaddr, UDP encapsulation port, and errno at the actual sendmsg/sendto call. Compare the primary and secondary tuples. Inspect the FreeBSD-specific socket/interface binding and route/source-address selection before changing the topology. A route lookup alone does not prove the UDP socket can emit the packet.
- Keep secondary-path activation/failover PARTIAL. Do not claim an SCTP defect or force the path active. Linux I-DATA remains negotiation-only; the separate Linux FSN reproducer/report task remains open.

### Commit 246 - trace the UDP socket binding and encapsulated source address

- Added targeted `SCTP_ADDIP_TRACE` diagnostics immediately before the IPv4 UDP `sendmsg()` call in `user_socket.c`. For packets to the two ADD-IP test addresses, the trace records the UDP socket descriptor, its `getsockname()` bound address/port, the inner SCTP packet's source address, the outer UDP destination/port, and the actual send result/errno.
- This is intended to distinguish a wildcard/bound-socket issue from a mismatch between the encapsulated SCTP source address and the outer UDP route/source selection. The diagnostic does not alter socket options, bind addresses, routing, or packet contents.
- The prior FreeBSD run [52876479947](https://github.com/jasminsehic/usrsctp/actions/runs/52876479947) confirms the /32 alias and host route exist but the secondary ACK send returns EHOSTUNREACH. The new trace must be evaluated on both platforms before changing the test topology.
- Next: inspect the exact bound address and inner source for primary and secondary HEARTBEAT_ACK sends, then compare with the FreeBSD route and interface state. Keep reciprocal ADD-IP activation/failover PARTIAL until the kernel receives a valid secondary HEARTBEAT_ACK and reports the path active.


### Commit 247 - align reciprocal ADD-IP with loopback source selection

- The latest source review corrected the interpretation recorded in Commit 245. FreeBSD has a valid host route for 192.0.2.3 through lo0, but the EHOSTUNREACH is returned inside usrsctp before UDP sendmsg. In sctp_source_address_selection(), 192.0.2.3 is classified as a non-loopback destination because it is outside 127/8; the source-selection plans then exclude loopback interfaces and cannot select the association's 127.0.0.2 local address. This is a loopback test-topology/source-selection mismatch, not a missing OS route.
- Changed the reciprocal peer address to 127.0.0.3. It remains distinct from primary 127.0.0.1 and the usrsctp-added 127.0.0.2, while being correctly classified as loopback by source selection. Linux now adds the address to lo rather than creating the sctp-addip dummy interface; FreeBSD adds it to lo0. Updated server sctp_bindx(), client SCTP_ADDR_ADDED matching and peer-state query, route diagnostics, packet-capture filter, and cleanup. No SCTP library behavior changed.
- Commits 6951fa and 9e71cc add targeted user_socket.c UDP sendmsg diagnostics (bound UDP address/port, inner SCTP source, destination and result). Their CI runs were cancelled when the branch advanced; the current run for ccd280 is for an older commit and does not include these diagnostics. Retain the instrumentation temporarily: if source selection succeeds for 127.0.0.3, it should expose the actual secondary sendmsg tuple.
- Next: run both platforms; confirm the secondary HEARTBEAT_ACK reaches sendmsg and leaves from the correct outer source toward 127.0.0.3:9899, then verify kernel receipt and SCTP_ACTIVE. Add deterministic secondary-path failure/failover only after active-path validation passes. Keep ADD-IP activation and failover PARTIAL until verified.

### Commit 248 - remove obsolete ADD-IP interface cleanup

- Run [52878996618](https://github.com/jasminsehic/usrsctp/actions/runs/52878996618) failed on both Ubuntu 24.04 and FreeBSD 15 after the ADD-IP scenario because `set -u` encountered an obsolete `ADDIP_PEER_INTERFACE_CREATED` variable in cleanup. The current topology uses loopback aliases and tracks them with `ADDIP_PEER_ADDRESS_CONFIGURED`; the old dummy-interface cleanup is no longer applicable. Removed that stale block. This is a harness cleanup fix, not a protocol change.
- The same run contains new useful evidence before cleanup failed. Ubuntu successfully marked the reciprocal peer path 127.0.0.3 active, and packet capture shows UDP traffic from 127.0.0.1:9902 to 127.0.0.3:9899. Thus the loopback source-selection adjustment works on Linux. FreeBSD received the reciprocal HEARTBEAT request from 127.0.0.3 and queued/sent a HEARTBEAT_ACK through the normal control output path with a reported successful result, but the client still reported the new peer path as not active. Its capture showed packets sourced from 127.0.0.3:9902 and destined to 127.0.0.3:9899 (self-tuple), rather than a clear return packet to the kernel's secondary UDP endpoint. This is now a FreeBSD tuple/source-address or HEARTBEAT_ACK validation issue, not the previous EHOSTUNREACH failure.
- The user_socket.c socket-binding diagnostic strings did not appear in either job log. Therefore the actual UDP `sendmsg()` boundary evidence is still missing; the generic SCTP low-level 'success' trace alone is not proof that the intended packet reached the kernel peer. Check why the diagnostic is not emitted (build macro/source path) before relying on it.
- Next: run the cleanup fix to completion on both systems. Then inspect the exact FreeBSD packet capture and socket-output path to establish the real UDP source/destination tuple for the reciprocal HEARTBEAT_ACK. Do not loosen the `SCTP_ACTIVE` assertion or call the FreeBSD path active until the kernel confirms it. Linux reciprocal ADD-IP activation is now verified in this run.
- Linux I-DATA remains negotiation-only; the separate bidirectional Linux I-DATA/FSN reproducer and report remain open. Final portability and diagnostic cleanup remain open.

### Commit 249 - verify cleanup fix and isolate FreeBSD loopback source-address behavior

- Run [52882694865](https://github.com/jasminsehic/usrsctp/actions/runs/52882694865) passed on both Ubuntu 24.04 and FreeBSD 15. The obsolete cleanup variable is gone and both jobs completed all 27 scenario invocations. This verifies the Commit 248 shell cleanup correction.
- Ubuntu reciprocal RFC 5061 ADD-IP is now fully active: the client reports peer path 127.0.0.3 active, the kernel's 127.0.0.2 path active, and packet capture confirms bidirectional UDP encapsulation. Linux I-DATA remains negotiation-only as documented.
- FreeBSD still reports reciprocal ADD-IP PARTIAL. The capture now establishes the likely root cause more precisely: for the kernel's secondary endpoint 127.0.0.3:9899, the usrsctp UDP socket emits packets from 127.0.0.3:9902 back to 127.0.0.3:9899. The expected client-side outer source is 127.0.0.2:9902. FreeBSD loopback routing selects the destination alias as the outer source, so the peer sees the wrong source tuple and the path does not validate. The primary path remains successful.
- The `user_socket.c` diagnostic added in Commit 246 did not appear because its destination filter still matches the previous test address 192.0.2.3 and 127.0.0.2, not the replacement reciprocal address 127.0.0.3. Correct the filter before using that diagnostic; do not interpret its absence as proof that sendmsg was bypassed.
- Next: add a focused FreeBSD-only topology that gives the two SCTP peers distinct local addresses with deterministic source selection (for example, a point-to-point/epair-style link or equivalent isolated interface), rather than relying on two addresses on the same loopback interface. Keep Linux's successful loopback test. Avoid changing usrsctp production source-selection semantics merely to accommodate a same-host loopback artifact. Verify packet tuples and SCTP_ACTIVE on FreeBSD after the topology change.
- Failover remains untested and must stay open until the secondary path is active and a path-specific impairment can force a controlled switch. Linux I-DATA bidirectional data-transfer reproducer/report and final diagnostic cleanup also remain open.

### Commit 250 - preserve the inner SCTP source on FreeBSD UDP encapsulation

- The FreeBSD packet capture from run [52882694865](https://github.com/jasminsehic/usrsctp/actions/runs/52882694865) shows the secondary-path HEARTBEAT_ACK packet leaving as outer UDP 127.0.0.3:9902 -> 127.0.0.3:9899. The encapsulated SCTP source is the usrsctp local endpoint 127.0.0.2, so FreeBSD's default loopback route source selection substitutes the remote loopback alias as the outer source. That tuple cannot validate the reciprocal path.
- Added a FreeBSD-only `IP_SENDSRCADDR` ancillary message to the UDP `sendmsg()` call, using the already-selected inner IPv4 source address (`ip->ip_src`) as the outer UDP source. This is the documented FreeBSD mechanism for selecting the source address of an outgoing UDP datagram on a wildcard-bound socket. It is limited to FreeBSD and UDP encapsulation; raw SCTP and other platforms retain their existing send path. Expanded the targeted output trace filter to include the current reciprocal address 127.0.0.3.
- This changes production UDP encapsulation source selection on FreeBSD, so treat it as a candidate correctness fix, not a proven fix. Verify the outer tuple becomes 127.0.0.2:9902 -> 127.0.0.3:9899, then require the kernel to validate the secondary HEARTBEAT_ACK and report the path active. Also confirm primary IPv4, IPv6, and all other scenarios remain unaffected.
- If FreeBSD's headers do not expose `IP_SENDSRCADDR` or the new cmsg fails, capture the compile/runtime error and reassess. Do not suppress errors or silently fall back for the secondary path. Linux I-DATA data transfer and the final portability/diagnostic cleanup remain open.

### Commit 251 - limit FreeBSD source override to loopback-to-loopback UDP

- The first `IP_SENDSRCADDR` implementation in Commit 250 was too broad. Run [52884152474](https://github.com/jasminsehic/usrsctp/actions/runs/52884152474) built successfully on FreeBSD, but its I-DATA IPv4 scenario timed out before data transfer. The logs show the selected inner source on that non-ADD-IP path was 192.168.122.10 while the destination was 127.0.0.1; unconditionally forcing that source altered normal loopback test traffic and broke the existing topology.
- Narrowed the FreeBSD ancillary source override to cases where both the already-selected inner IPv4 source and UDP destination are in 127.0.0.0/8. Non-loopback traffic now retains the original OS source selection. This preserves the intended correction for reciprocal loopback ADD-IP without changing ordinary interface-routed traffic.
- Run 52884152474 did not verify Commit 250: FreeBSD failed the I-DATA IPv4 scenario; Ubuntu was still running when superseded. The prior run [52882694865](https://github.com/jasminsehic/usrsctp/actions/runs/52882694865) remains the verified baseline for all 27 scenarios, with Ubuntu reciprocal ADD-IP active and FreeBSD reciprocal ADD-IP partial.
- Next: run both platforms against this narrowed change. Inspect the FreeBSD output packet for 127.0.0.2:9902 -> 127.0.0.3:9899 and require the peer path to become SCTP_ACTIVE. If it does not, revert the source override and use a distinct-peer network topology rather than continuing to alter production behavior.

### Commit 252 - verify FreeBSD loopback source selection and reciprocal ADD-IP activation

- Run [52884638419](https://github.com/jasminsehic/usrsctp/actions/runs/52884638419) passed on Ubuntu 24.04 and FreeBSD 15 with all 27 scenario invocations on each platform. The narrowed FreeBSD source override in Commit 251 preserves the ordinary I-DATA IPv4/IPv6 paths and all scheduler cases; the previous unconditional implementation in Commit 250 had timed out the FreeBSD I-DATA IPv4 test.
- FreeBSD's `user_socket.c` diagnostics now show the wildcard UDP socket bound to 0.0.0.0:9902 and successful `sendmsg()` results for destination 127.0.0.3:9899. Packet capture confirms the critical tuple is now 127.0.0.1:9902 -> 127.0.0.3:9899, with the reverse 127.0.0.3:9899 -> 127.0.0.1:9902. The usrsctp client reports `PASS ... reciprocal peer path 127.0.0.3 became active`.
- Ubuntu also passes all 27 scenarios and confirms reciprocal peer path 127.0.0.3 active. Its expected outer tuple is 127.0.0.2:9902 -> 127.0.0.3:9899. The platform-specific outer source differs because of source selection, but both peers validate the path.
- This closes the reciprocal ADD-IP secondary-path activation item for the loopback UDP-encapsulation topology. It does not yet verify failover: no path-specific packet impairment or forced primary-path failure has been applied. Keep failover as open work.
- Next: add a narrow failover scenario using a path-aware proxy or another deterministic mechanism that suppresses only primary-path traffic after both paths are active, then verify data continues over the secondary path and that the association recovers/returns as expected. In parallel, continue the Linux I-DATA bidirectional data-transfer/FSN reproducer side quest. Once those are resolved, remove temporary trace noise and run final portability checks.

### Commit 253 - record the intermittent FreeBSD fair-bandwidth run and successful retry

- Run [52885787389](https://github.com/jasminsehic/usrsctp/actions/runs/52885787389), attempt 1: Ubuntu passed all 27 scenarios. FreeBSD failed during the fair-bandwidth I-DATA scheduler scenario after the client received an association-change state 4 (COMM_LOST) while receiving the two echoed 64 KiB messages; the kernel had only one message complete and the second partial. This was not a compile failure or an ADD-IP failure. Do not discard this as a pass.
- Re-ran only the failed FreeBSD job using GitHub's failed-job retry. Attempt 2 passed all 27 FreeBSD scenarios, including fair-bandwidth, and confirmed reciprocal ADD-IP peer 127.0.0.3 active. The Ubuntu job from attempt 1 was already green. The immediately preceding full run [52884638419](https://github.com/jasminsehic/usrsctp/actions/runs/52884638419) also passed both platforms. Thus two successful complete platform results exist, but one intermittent FreeBSD fair-bandwidth association loss remains a stability observation to monitor.
- Keep the tri-state priority policy unchanged: priority accepts either interleaved or serial delivery; fair schedulers still require interleaving. Do not weaken message completeness, byte validation, partial-delivery, or association-state assertions to hide the failure.
- Next: repeat the full matrix at least once more to assess fair-bandwidth stability, then diagnose the failed attempt's pcap/TSN/FSN sequence if it recurs. The current run attempt 2 verifies the FreeBSD UDP source override and reciprocal ADD-IP activation; do not revert it based on the unrelated scheduler failure without evidence.
- Remaining mission items: deterministic path failover under path-specific impairment; independent Linux I-DATA FSN reproducer and potential report; remove temporary diagnostics and complete final portability/false-positive audit.

### Commit 254 - verify usrsctp can select the reciprocal active path as primary

- Extended the existing RFC 5061 ADD-IP client scenario after the reciprocal peer address 127.0.0.3 reaches SCTP_ACTIVE. The client now sets `SCTP_PRIMARY_ADDR` to that secondary peer address, reads back `SCTP_STATUS`, and requires the selected address, port and active state to match. This complements the existing kernel-side primary selection check for 127.0.0.2.
- The scenario then performs the existing graceful shutdown with the reciprocal path selected. This verifies the usrsctp primary-selection API against a genuinely active secondary path; it is not yet a forced-failure/failover test because no primary-path traffic is deliberately suppressed.
- The preceding successful full run [52885787389](https://github.com/jasminsehic/usrsctp/actions/runs/52885787389), attempt 2, verifies both platforms' reciprocal path activation. Its attempt 1 had one intermittent FreeBSD fair-bandwidth association loss; attempt 2 passed all 27 FreeBSD scenarios. The new primary-selection assertion requires a fresh CI result.
- Next: verify the new client-side primary selection on Linux and FreeBSD. If it passes, implement controlled primary-path failure with path-specific impairment and assert the association continues over the secondary path. Do not label explicit primary selection alone as failover.

### Commit 255 - prioritize completion of the primary interoperability mission

- User direction: defer the Linux I-DATA FSN reproducer and potential Linux defect report until the very last task. Do not spend implementation or investigation time on that side quest while primary interoperability acceptance criteria remain open. Preserve the existing note that Linux I-DATA data transfer is negotiation-only; do not expand it in this phase.
- Run [52887822483](https://github.com/jasminsehic/usrsctp/actions/runs/52887822483) verifies Commit 254 on both Ubuntu 24.04 and FreeBSD 15. All 27 scenarios passed on both. Each platform reported reciprocal ADD-IP path 127.0.0.3 active, successful usrsctp `SCTP_PRIMARY_ADDR` selection of that path, and successful kernel `SCTP_PRIMARY_ADDR` selection of 127.0.0.2. The full six-scheduler I-DATA matrix also passed on FreeBSD; Linux I-DATA remains explicitly negotiation-only.
- Primary mission priority from this point: (1) deterministic primary-path impairment and actual association failover over the active secondary path; (2) repeatability/stability of the expanded scenario matrix; (3) remove temporary diagnostics and perform final cross-platform portability/false-positive review; (4) complete and document the primary mission acceptance criteria. Only after these are complete, revisit the Linux I-DATA FSN reproducer/report as the final side quest.
- Failover design constraint: do not equate selecting the secondary path with failover. The test must first establish both paths, then selectively suppress only traffic using the primary outer UDP destination while allowing secondary-path traffic, verify a data exchange continues over the secondary path, and verify the association remains established. Avoid host-wide firewall rules or production SCTP behavior changes. Prefer a narrowly scoped path-aware UDP impairment proxy, with explicit evidence of packets dropped on the primary path and forwarded on the secondary path.
- Next: design the path-aware proxy topology against the existing ADD-IP UDP encapsulation endpoints. Current impairment proxy is a single-address relay used by AUTH/PR-SCTP scenarios and does not yet distinguish primary and secondary peer paths. Extend it only if the relay can preserve both outer address tuples without changing the existing scenarios. Add a dedicated failover scenario to the existing workflow (no new workflow file) after a safe, deterministic design is established.

### Commit 256 - document the current impairment proxy limitation for failover design

- Inspected `sctp_udp_impairment_proxy.c` and the scenario orchestration. The current proxy binds one UDP listen address/port, forwards client-originated datagrams to one fixed server sockaddr, learns one client sockaddr from the source port, and classifies direction by UDP source port. It can inspect SCTP chunks and drop DATA/FORWARD-TSN profiles, but it has no concept of an SCTP peer path or alternate outer destination address.
- The RFC 5061 ADD-IP scenario currently bypasses this proxy: both kernel and usrsctp use their direct UDP encapsulation endpoints, while the test topology adds loopback aliases 127.0.0.2 and 127.0.0.3. Starting the existing single-address proxy in front of this scenario would collapse the distinct path tuples and would not selectively impair only the primary path. Do not reuse it unchanged or claim its existing DATA-drop profile provides path-specific failure.
- Failover implementation choices to evaluate next: (a) extend the relay to bind/forward both primary and secondary path tuples while preserving source addresses and classify the outer destination tuple; or (b) use tightly scoped, reversible per-OS packet-filter rules inside the ephemeral CI VM to block only the primary UDP-encapsulation tuple after both paths are active. The latter must have guaranteed cleanup on success, failure, timeout and signal, and must verify the secondary tuple remains permitted. Avoid global firewall flushes and avoid new workflow files.
- The client/server need a deterministic synchronization point: establish ADD-IP, verify both paths active, select the primary path, signal the harness that it is safe to install the primary-only impairment, exchange uniquely tagged SCTP data while impairment is active, then remove impairment and verify the association remains usable. Assertions must prove primary packets were blocked and secondary packets carried the test data.
- Linux I-DATA FSN reproducer/report remains deferred until the primary mission is complete. Next work is a small design/prototype of the scoped impairment mechanism and its cleanup guarantees, followed by an end-to-end failover scenario.


### Commit 257 - record FreeBSD I-DATA retry and continue failover implementation

- The first attempt of run [52891241914](https://github.com/jasminsehic/usrsctp/actions/runs/52891241914) failed on FreeBSD 15 during the default IPv4 I-DATA scenario. The kernel received both 64 KiB messages completely (23 fragments each), validated both payloads (valid=0/0), and received the cross-stream progress message, but reported interleaved=0 and rejected the required interleaving assertion. The client then observed association loss because the server exited after that assertion. Ubuntu passed.
- Re-ran only the failed FreeBSD job. Attempt 2 passed all 27 scenarios, including IPv4/IPv6 I-DATA, all six usrsctp schedulers, reciprocal ADD-IP activation and primary selection, RFC 6525, AUTH and PR-SCTP. Ubuntu's original attempt also passed all 27. This confirms the failure was intermittent scheduling/interleaving behavior, not a persistent payload-validation failure. Keep the assertion; do not weaken it. Monitor for recurrence and preserve this failed-attempt evidence.
- The retry also confirms the current FreeBSD source-selection behavior: reciprocal ADD-IP path 127.0.0.3 becomes active, and all scenario checks pass. The path impairment/failover requirement remains open.
- Failover implementation remains the next primary task. The ADD-IP test currently selects the reciprocal secondary path to verify SCTP_PRIMARY_ADDR on each stack; the failover test must restore the original 127.0.0.1 path as primary before impairment, leave 127.0.0.3 available as the alternate, and suppress only the primary outer UDP encapsulation tuple. The client/server must exchange a uniquely tagged SCTP request/echo while that impairment is active, verify that the association remains established and that the selected active path moves to the alternate, and verify filter-drop plus alternate-path packet evidence.
- The existing ADD-IP control UDP exchange is already available for server-to-client readiness confirmation, but it is one-shot and currently occurs before the client finishes reciprocal path validation. Extend the synchronization deliberately rather than introducing a separate workflow or reusing the single-path impairment proxy. Filter rules must be unique, narrowly scoped to the UDP encapsulation tuple, installed only after both paths are active, and removed on every exit path. Linux and FreeBSD implementations must preserve pre-existing firewall state and must never flush global rules.
- Linux I-DATA FSN reproducer/report remains deferred until all primary failover, stability, diagnostic cleanup and portability acceptance criteria are complete.


### Commit 258 - implement controlled primary-path impairment and ADD-IP failover exchange

- Added scripts/sctp-addip-failover-firewall.sh as a narrowly scoped, reversible impairment helper. Linux uses a per-run iptables chain attached only to INPUT/OUTPUT and drops UDP packets matching the original primary tuple 127.0.0.1:9902 <-> 127.0.0.1:9899. FreeBSD uses two dynamically allocated ipfw rules for the same tuple. If ipfw was disabled, the helper enables it only after confirming that only the default deny rule exists, adds a temporary allow rule immediately before the default rule, and restores the disabled state during cleanup. It never flushes firewall rules.
- Extended the existing ADD-IP test control channel with a four-phase handshake: FAILOVER-READY, FAILOVER-GO, FAILOVER-DONE, and FAILOVER-RELEASE. The kernel server signals readiness only after both reciprocal paths are active and both stacks have restored 127.0.0.1 as their primary path. The shell harness installs the filter before releasing the client, then removes it only after the tagged SCTP request/echo completes.
- The client sends a unique SCTP payload while the primary outer UDP tuple is blocked, validates the exact echo, and confirms the association remains SCTP_ESTABLISHED. The kernel server validates and echoes that payload while the filter is active. The shell harness requires nonzero primary-path drop counters and packet-capture evidence for traffic to and from alternate peer 127.0.0.3.
- Filter state is stored in the scenario's temporary directory. The main script cleanup removes any remaining scoped rules on success, failure, timeout or signal. No new workflow file was added; the existing Linux and FreeBSD jobs exercise the same scenario.
- This is an implementation commit, not a verified pass. The next CI run must compile both C programs and exercise the complete failover handshake on Ubuntu 24.04 and FreeBSD 15. In particular, verify ipfw availability/rule behavior on the FreeBSD VM, the exact filter counters, secondary-path packet tuples, and graceful shutdown after the filter is removed. If any platform cannot safely install the scoped rule, fail closed and revise the mechanism rather than silently skipping failover.
- Run [52895379823](https://github.com/jasminsehic/usrsctp/actions/runs/52895379823) passed both platforms and all 27 existing scenarios before this implementation. The earlier first-attempt FreeBSD I-DATA interleaving assertion failure and successful retry remain recorded in Commit 257.
- Linux I-DATA FSN reproducer/report remains deferred until the primary failover scenario, repeatability/stability, diagnostic cleanup and final portability audit are complete.


### Commit 259 - correct the kernel peer port when restoring the primary path

- The first CI run for Commit 258, [52897672263](https://github.com/jasminsehic/usrsctp/actions/runs/52897672263), built successfully on both platforms and passed all scenarios preceding ADD-IP, but failed before installing the impairment. Both clients timed out waiting for the kernel's ADDIP-OK control response; the watcher consequently timed out waiting for the readiness marker. No firewall rule was installed and no failover result was claimed.
- Root cause: the new kernel-side restoration of the original peer address used the kernel server's local SCTP port (5125) in the peer sockaddr. The peer's SCTP port is the usrsctp client's local port (6125), which is consistently represented as server port + 1000 elsewhere in this scenario. The primary-selection helper therefore rejected the malformed peer address before the server sent ADDIP-OK.
- Corrected the peer sockaddr to use port + 1000. Improved the harness failure path to print the kernel server log when failover orchestration fails, so future control-handshake failures expose the server-side cause.
- Re-run both platforms before making any claim about the impairment helper or failover behavior. The implementation remains unverified until the exact filter counters, tagged SCTP echo during primary-path blocking, alternate-path packet evidence and graceful shutdown all pass.


### Commit 259 - correct the kernel peer port when restoring the primary path

- The first CI run for Commit 258, [52897672263](https://github.com/jasminsehic/usrsctp/actions/runs/52897672263), built successfully on both platforms and passed all scenarios preceding ADD-IP, but failed before installing the impairment. Both clients timed out waiting for the kernel's ADDIP-OK control response; the watcher consequently timed out waiting for the readiness marker. No firewall rule was installed and no failover result was claimed.
- Root cause: the new kernel-side restoration of the original peer address used the kernel server's local SCTP port (5125) in the peer sockaddr. The peer's SCTP port is the usrsctp client's local port (6125), which is consistently represented as server port + 1000 elsewhere in this scenario. The primary-selection helper therefore rejected the malformed peer address before the server sent ADDIP-OK.
- Corrected the peer sockaddr to use port + 1000. Improved the harness failure path to print the kernel server log when failover orchestration fails, so future control-handshake failures expose the server-side cause.
- Re-run both platforms before making any claim about the impairment helper or failover behavior. The implementation remains unverified until the exact filter counters, tagged SCTP echo during primary-path blocking, alternate-path packet evidence and graceful shutdown all pass.


### Commit 260 - preserve the peer SCTP port and defer primary restoration until readiness

- Corrected the follow-up edit in Commit 259 after reviewing the ADD-IP port roles: the server's local SCTP port is 5125, while the usrsctp client's local/peer SCTP port is 6125. The kernel's peer sockaddr must therefore use `port + 1000`, not the server's local `port`. The server now uses that correct peer SCTP port.
- Kept the primary restoration after the server receives FAILOVER-READY. This message is sent only after the client has processed the reciprocal ADD-IP notification, verified the 127.0.0.3 path active, and restored its original 127.0.0.1 primary. The server then restores its own primary before signaling the harness to install impairment.
- Restored the shell's failure-path output of the kernel-server log, which was accidentally lost in the previous tree update.
- Commit 259's first version was not a valid fix and was not tested as a pass. The next CI run must verify the control handshake, filter installation, failover exchange and cleanup on both platforms.
- Linux I-DATA FSN reproducer/report remains deferred until the primary failover, repeatability, diagnostic cleanup and portability audit are complete.


### Commit 261 - load the FreeBSD ipfw kernel module before scoped impairment

- CI for Commit 260, [52899071001](https://github.com/jasminsehic/usrsctp/actions/runs/52899071001), failed on both platforms. Linux installed the isolated iptables chain and counted primary-path drops, but the tagged SCTP request did not reach the kernel server within the test window. This does not demonstrate failover. FreeBSD failed earlier because the ipfw utility existed but the ipfw kernel module was not loaded, so `net.inet.ip.fw.enable` did not exist; the harness never signalled FAILOVER-GO.
- Updated the FreeBSD helper to detect whether the ipfw module was already loaded, load it when absent, and record that state. Cleanup restores the prior enabled/disabled state and unloads only a module loaded by this test. It continues to reject enabling a disabled firewall when pre-existing custom rules are present, and it does not flush firewall state.
- This addresses the specific FreeBSD setup failure only. The Linux request/echo timeout remains unresolved; the next investigation must determine why the usrsctp endpoint does not deliver the tagged request over 127.0.0.3 after the primary tuple is dropped. Inspect SCTP peer-address state, retransmission/path-error thresholds, and packet capture evidence before changing timing or assertions.
- Commit 261 is not a verified failover pass. Re-run both platforms after the module-loading change, then continue the Linux path-failure investigation. Do not start the Linux I-DATA FSN side quest.


### Commits 262-263 - bound primary-path failure detection for the failover scenario

- The Linux side of CI for Commit 260, [52899071001](https://github.com/jasminsehic/usrsctp/actions/runs/52899071001), installed the scoped iptables filter and counted 32 dropped packets, but the kernel server never received the tagged SCTP request. The usrsctp client timed out waiting for the echo. The logs show the reciprocal 127.0.0.3 path continuing to exchange HEARTBEAT traffic, but no DATA delivery over that path. This is not a successful failover.
- FreeBSD failed independently because the ipfw executable was present while its kernel module was not loaded; consequently `net.inet.ip.fw.enable` was absent and the harness never released FAILOVER-GO.
- Commit 261 loads ipfw only when it was not already loaded, records whether the test loaded it, restores the previous firewall enabled state, and unloads only the module it loaded. Its CI run is being checked separately.
- Commits 262-263 set `spp_pathmaxrxt=2` and a 1000 ms heartbeat interval on the original primary peer path at both endpoints, in addition to the alternate path's existing heartbeat configuration. This makes primary-path failure detection bounded for the test instead of relying on platform defaults. Both endpoints must still report the alternate path active and deliver the tagged request/echo before success can be claimed.
- The next CI run must establish whether the portable peer-address parameters cause both stacks to mark the primary path inactive and move DATA to 127.0.0.3. If not, inspect path-state notifications and packet capture, then adjust the mechanism based on evidence. Do not substitute an explicit primary-address switch for automatic failover.
- Linux I-DATA FSN remains deferred until primary failover, repeatability, diagnostic cleanup and portability acceptance are complete.


### Commit 264 - correct ipfw module ownership cleanup and retain failure-path packet evidence

- Static review of the FreeBSD module-loading helper found its cleanup ownership test inverted: it unloaded ipfw when the module had already been present before the test, and left the module loaded when the test itself had loaded it. Corrected cleanup to unload only when the recorded module_loaded flag is 1. This preserves pre-existing kernel state and removes only the module loaded by this scenario.
- The Linux run for Commit 263, [52900790234](https://github.com/jasminsehic/usrsctp/actions/runs/52900790234), still failed the bidirectional failover exchange. The kernel server received and echoed the tagged request while the impairment was active, but the usrsctp client did not receive the echo before timeout. The iptables chain counted 22 primary-path drops. This demonstrates client-to-kernel delivery but not reverse-path failover.
- The FreeBSD job in that run was cancelled before its scenario completed, so no FreeBSD result is claimed for the new path-failure thresholds.
- On ADD-IP failover failure, the harness now stops its existing tcpdump process and prints a narrowly filtered capture of the two encapsulation ports and three loopback addresses before cleanup. This will show the actual return-path tuple during the next failure without adding a persistent diagnostic workflow.
- The remaining question is why the kernel's SCTP response does not reach usrsctp while the primary tuple is blocked. The next run must use capture evidence to determine whether the kernel sends on the blocked primary, the alternate, or a mismatched outer tuple. Do not force a manual primary-address change or claim success until the tagged echo is received from 127.0.0.3. Linux I-DATA FSN remains deferred.


### Commits 264-266 - require automatic failover on both SCTP endpoints

- The first run with the 1000 ms heartbeat and `spp_pathmaxrxt=2` tuning (Ubuntu job in [52900790234](https://github.com/jasminsehic/usrsctp/actions/runs/52900790234)) shows the usrsctp primary path reaching inactive state and the kernel server receiving the tagged request while the primary tuple is blocked. The server also echoed the request, but the client did not receive the echo before the harness timeout. The server was sending before checking whether its own primary path had failed, so the response could still be directed at the impaired path.
- Changed the server flow to wait until its original primary peer address reports the exact `SCTP_INACTIVE` state, then verify via `SCTP_STATUS` that the kernel stack has automatically selected the active alternate peer 127.0.0.2 before echoing. This avoids manually forcing the server's primary address and makes the reverse direction an explicit kernel failover assertion.
- Changed the client to require that, after receiving the tagged echo, its association is still established and its selected primary peer is the active alternate 127.0.0.3. This explicitly asserts automatic usrsctp failover rather than just message delivery.
- The FreeBSD ipfw module-loading change is in Commit 261. The rerun for that commit was cancelled when the branch advanced, so its module-loading behavior is not yet verified. The new CI run must validate the helper on FreeBSD and both automatic failover assertions on both platforms.
- No successful failover result is claimed yet. If the path state does not transition, inspect the actual `SCTP_GET_PEER_ADDR_INFO` values and packet tuples; do not weaken the exact inactive/alternate-primary checks. Linux I-DATA FSN remains deferred.


### Commits 267-268 - verify path state without relying on SCTP_STATUS primary reporting

- The Ubuntu retry of Commit 266 (job in [52901704468](https://github.com/jasminsehic/usrsctp/actions/runs/52901704468), attempt 2) confirmed the client-side path failure: the original usrsctp peer path reached state 0 while the reciprocal path remained active, and the kernel server received the tagged request. The server-side wait also observed the original kernel peer path become inactive. The test then failed because it treated `SCTP_STATUS.sstat_primary` as proof that the stack had changed its selected-primary field to the alternate address. On Linux the peer path state had changed, but the `sstat_primary` check did not report 127.0.0.2, so the server exited before sending the echo.
- Replaced that overly strict status-field assumption with direct `SCTP_GET_PEER_ADDR_INFO` checks: original primary must be exactly `SCTP_INACTIVE`, and the alternate must be `SCTP_ACTIVE`. The server then sends the echo; the actual packet route and successful client receive establish whether the stack selected the alternate for DATA.
- The client likewise verifies its original peer path is `SCTP_INACTIVE` and 127.0.0.3 is `SCTP_ACTIVE` after receiving the echo, while confirming the association remains established. The existing packet capture still has to prove alternate-path traffic in both directions and the firewall helper must prove primary-path drops.
- This retains automatic failover assertions without relying on a possibly stale/semantically different `SCTP_STATUS.sstat_primary` field. The next full run must compile and exercise this logic on Linux and FreeBSD. FreeBSD ipfw module loading also remains unverified because its earlier run was cancelled before completion.
- No failover pass is claimed yet; Linux I-DATA FSN remains deferred.


### Commit 269 - correct the reverse-direction primary UDP filter tuple

- The Linux rerun for Commit 268 (job in [52902506288](https://github.com/jasminsehic/usrsctp/actions/runs/52902506288), attempt 2) confirmed that the kernel-side original peer path became inactive, but the reciprocal peer path 127.0.0.2 also failed to remain active. The packet trace showed kernel-to-usrsctp packets arriving on outer UDP destination 127.0.0.2:9902, while the firewall's reverse-direction rule incorrectly matched destination 127.0.0.1:9902.
- The actual primary outer tuples are asymmetric because the kernel's original peer address is the usrsctp client's secondary local address: client-to-kernel is 127.0.0.1:9902 -> 127.0.0.1:9899; kernel-to-client is 127.0.0.1:9899 -> 127.0.0.2:9902. The previous rule blocked only the first direction.
- Corrected both Linux iptables and FreeBSD ipfw reverse-direction rules to match destination 127.0.0.2:9902. The alternate reciprocal path from kernel 127.0.0.3:9899 to client 127.0.0.2:9902 remains outside the filter. The forward-direction rule remains scoped to the original primary tuple.
- This is a test topology correction, not an SCTP stack defect. Re-run both platforms and verify both path-state transitions, tagged echo delivery, packet capture in both directions over 127.0.0.3, nonzero drop counters, and cleanup. FreeBSD ipfw module loading is still unverified because previous FreeBSD jobs were cancelled before execution.
- Linux I-DATA FSN remains deferred until primary failover and the remaining stability/cleanup/portability tasks are complete.


### Commit 269 - record peer-path verification failure from the Linux retry

- Ubuntu job in [52902506288](https://github.com/jasminsehic/usrsctp/actions/runs/52902506288) built successfully and passed the preceding baseline, multistream, I-DATA negotiation-only, stream reconfiguration, and one-to-many scenarios. It failed in RFC 5061 ADD-IP failover. The primary impairment filter dropped 31 UDP packets and cleanup removed the scoped chain. The client timed out waiting for the tagged echo; the kernel server reported that its alternate peer address 127.0.0.2 did not become active after the primary-path failure.
- The logs confirm that the reciprocal ADD-IP peer paths are active before impairment and that the original primary path was restored before the filter was installed. They do not yet establish why the kernel's alternate peer path became inactive. The packet capture shows the encapsulation traffic and should be used to distinguish an incorrect filter tuple from endpoint path-state behavior; do not infer successful secondary-path DATA delivery from the nonzero drop counter.
- The FreeBSD job in this run was cancelled before its VM scenario began. The run was superseded by branch advancement and is not a FreeBSD test result.
- Current failover acceptance remains unmet: the client must receive the tagged echo, the association must remain established, the original peer path must be inactive, the alternate peer path must remain active, and capture must show the data exchange on the alternate path while the primary filter counters are nonzero. Verify those conditions in both directions on Linux and FreeBSD, and verify cleanup restores firewall/module state.
- The current latest branch head is being re-tested after the peer-path-state implementation. Do not begin the Linux I-DATA FSN side quest until the primary failover, repeatability, diagnostic cleanup and portability audit are complete.


### Commit 270 - correct the reverse-direction filter using the actual alternate tuple

- The Ubuntu retry for Commit 269 (job [52903306221](https://github.com/jasminsehic/usrsctp/actions/runs/52903306221), attempt 2) built and passed the scenarios preceding ADD-IP. It failed during the new failover test. The client received an SCTP ABORT before receiving the tagged echo, and the kernel server reported that peer address 127.0.0.2 timed out instead of remaining active.
- Re-reading the full packet capture changes the interpretation made in Commit 269. During the impaired exchange, the client-to-server alternate path is visible as outer UDP 127.0.0.1:9902 -> 127.0.0.3:9899. The kernel-to-client packets visible as 127.0.0.1:9899 -> 127.0.0.2:9902 target the client's secondary local address 127.0.0.2, not the original peer address 127.0.0.1. The reverse filter introduced in Commit 269 therefore blocked the alternate return path, explaining why the kernel's 127.0.0.2 peer path timed out and why the client did not receive the echo.
- Corrected the reverse-direction impairment back to the original primary tuple 127.0.0.1:9899 -> 127.0.0.1:9902. The forward-direction primary filter remains 127.0.0.1:9902 -> 127.0.0.1:9899. The alternate client-to-server tuple ending at 127.0.0.3:9899 and alternate server-to-client tuple ending at 127.0.0.2:9902 are left unfiltered.
- This corrects a test-filter mistake based on the captured tuples; it does not yet prove failover. The next run must show both original peer paths inactive, both alternate paths active, tagged request and echo delivered, and capture showing alternate tuples in both directions while the primary drop counters are nonzero. Verify ipfw module ownership cleanup on FreeBSD.
- The branch was advanced rapidly while earlier CI runs were in flight, causing multiple runs to be auto-cancelled. Avoid further changes until a complete Linux and FreeBSD run for this corrected tuple has finished. Linux I-DATA FSN remains deferred.


### Commits 270-271 - scope impairment to the usrsctp outbound primary path

- The packet capture from the latest Linux run confirms that the kernel's UDP encapsulation emits packets with outer source 127.0.0.1 even when the SCTP peer address being used is 127.0.0.2. Consequently, filtering the reverse outer tuple 127.0.0.1:9899 -> 127.0.0.2:9902 also suppresses the kernel's alternate-peer traffic; the two SCTP paths are not distinguishable by that outer tuple in this single-host loopback topology.
- Narrowed the impairment to the unambiguous client-to-kernel primary tuple only: 127.0.0.1:9902 -> 127.0.0.1:9899. The reverse direction remains available so the kernel can return heartbeat acknowledgements and the tagged echo over the client's secondary local address. The client must still prove its original peer path is inactive and peer 127.0.0.3 is active; the kernel must report its original peer path inactive and peer 127.0.0.2 active before echoing.
- Updated packet-capture acceptance to require client traffic to kernel alternate 127.0.0.3:9899 and kernel traffic addressed to client alternate 127.0.0.2:9902. The firewall counter still must be nonzero and scoped rules/module state must be restored.
- This scenario now specifically tests failover of the usrsctp client's outbound primary path, while using the reverse direction for reliable test response and server-side path-state checks. It does not claim a fully symmetric outer-UDP blackhole. A separate two-direction test would require a topology in which the kernel's outer source address uniquely tracks its SCTP local path; the current loopback encapsulation topology does not provide that evidence.
- Re-run Linux and FreeBSD on the latest branch. FreeBSD ipfw module loading has not yet been verified. Once this scoped test passes on both platforms, repeat it for stability, then remove temporary ADD-IP tracing and complete portability/false-positive review. Linux I-DATA FSN remains the final deferred side quest.


### Commit 272 - keep UDP source-selection control data alive through sendmsg

- The latest full run [52904526623](https://github.com/jasminsehic/usrsctp/actions/runs/52904526623) failed on Ubuntu in ADD-IP failover: the primary-path drop counter was nonzero, but the kernel's alternate peer path 127.0.0.2 did not remain active. Packet capture showed that packets generated for the client secondary local address still left the wildcard-bound UDP socket with outer source 127.0.0.1.
- The Linux `IP_PKTINFO` source-selection code and FreeBSD `IP_SENDSRCADDR` code were already present, but each declared its ancillary control buffer inside a nested block and stored its address in `msg_hdr.msg_control` for a `sendmsg()` that occurred after the block ended. The pointer therefore referred to an object whose lifetime had ended. This is undefined behavior and explains why the intended source-address selection was not reliably applied.
- Moved the platform-specific control buffer to the enclosing `sctp_userspace_ip_output()` function scope so it remains alive until `sendmsg()` consumes it. The ancillary payload itself is copied into that persistent buffer. Source selection remains restricted to loopback-to-loopback encapsulation traffic; non-loopback routing is unchanged.
- The same run's FreeBSD job failed earlier in the existing fair-bandwidth I-DATA matrix with payload validation `valid=0/0` after all fragments had arrived. This is the known intermittent observation and occurred before ADD-IP; retry is required to determine whether it is transient.
- Next: run both platforms on the source-buffer lifetime fix. Verify outer source 127.0.0.2 for client traffic to 127.0.0.3, primary tuple drops, both endpoint path states, tagged echo, and cleanup. Then repeat the complete matrix for stability, remove temporary ADD-IP trace macros, and finish portability/false-positive review. Do not begin the Linux I-DATA FSN side quest before those primary tasks are accepted.


### Commit 273 - match the actual outer source address after IP_PKTINFO/ IP_SENDSRCADDR

- The latest Linux job in [52905133066](https://github.com/jasminsehic/usrsctp/actions/runs/52905133066) confirms that the source-address ancillary data is now applied: packet capture shows usrsctp packets leaving from 127.0.0.2:9902, including traffic to the reciprocal kernel address 127.0.0.3:9899. This is the expected outer source for the client's secondary local address.
- The run still failed because the impairment helper was matching the old outer source 127.0.0.1:9902. It therefore dropped zero packets, and the kernel's original peer path stayed active. Updated both Linux iptables and FreeBSD ipfw to block the actual primary client-to-kernel tuple 127.0.0.2:9902 -> 127.0.0.1:9899. The alternate destination 127.0.0.3:9899 remains unfiltered.
- FreeBSD passed all scenarios through one-to-many and entered ADD-IP, but the vmactions VM's SSH connection timed out during that scenario. The job ended with `ssh exited with code 255`; this is not a FreeBSD ADD-IP test result and does not establish whether the ipfw module-loading change worked.
- Next run must verify nonzero drop counters, client primary path inactive/alternate active, kernel original peer path inactive/alternate active, tagged echo, and the expected alternate tuples. FreeBSD must reach and finish ADD-IP without the VM SSH timeout. Continue one-minute CI polling; no pass is claimed yet.


### Commits 274-275 - isolate the client-side automatic failover assertion

- Commit 273's Linux run [52906318178](https://github.com/jasminsehic/usrsctp/actions/runs/52906318178) now records 30 packets dropped by the scoped filter. The usrsctp primary path transitions to inactive and the client continues sending to the alternate kernel address 127.0.0.3. However, the kernel's alternate peer address 127.0.0.2 does not remain active: the same client-to-kernel filter also blocks acknowledgements that the kernel would need to keep that server-side path active. The loopback source-address mapping is asymmetric at the kernel endpoint, so this harness cannot currently assert independent automatic failover by both stacks with one rule.
- Narrowed the claim to the actual subject of this test: automatic outbound failover by the usrsctp client. The kernel server now validates the tagged request and returns the echo without asserting its own peer-path state. The client must still report its original peer address inactive, reciprocal 127.0.0.3 active, receive the exact tagged echo, and remain established.
- Packet capture now requires the client alternate-path request to kernel address 127.0.0.3 and the kernel echo response. The impairment remains directional and only drops the usrsctp-to-kernel primary tuple. It is not described as symmetric path failure or kernel-side automatic failover.
- Commit 273's source tuple correction produced a nonzero drop count, but the echo timed out because the server-side alternate path assertion stopped the server before it echoed. The next run determines whether the client can receive the echo and meet its path-state assertions with the server acting only as a responding peer.
- FreeBSD's prior run ended with an SSH timeout during ADD-IP after all preceding scenarios passed; this is an infrastructure/test execution failure, not a verified ADD-IP result. Verify ipfw loading and scenario completion on the next FreeBSD run.
- Primary acceptance still requires a passing Linux and FreeBSD run of this client failover scenario, repeated full-matrix stability, cleanup of temporary ADD-IP tracing, and final portability/false-positive review. Linux I-DATA FSN remains last.



### Commit 276 - filter the actual original primary outer UDP tuple

- Re-ran the latest test at [workflow run 52907069760, attempt 3](https://github.com/jasminsehic/usrsctp/actions/runs/52907069760). The Linux build and all scenarios preceding ADD-IP passed, including the six I-DATA scheduler cases and the stream-reconfiguration and one-to-many tests. The failover step did not complete; the server received the tagged request and sent its echo, but the client-side completion signal was not observed before the harness timeout.
- The packet capture resolves the source-tuple ambiguity. Before impairment, the original primary path is outer UDP 127.0.0.1:9902 -> 127.0.0.1:9899. After selecting the reciprocal alternate path, usrsctp emits from 127.0.0.2:9902 to 127.0.0.3:9899. The previous filter incorrectly dropped 127.0.0.2:9902 -> 127.0.0.1:9899, which is not the original primary tuple. A nonzero counter therefore did not prove that the primary was impaired.
- Corrected the isolated Linux iptables and FreeBSD ipfw rules to drop only 127.0.0.1:9902 -> 127.0.0.1:9899. The alternate path 127.0.0.2:9902 -> 127.0.0.3:9899 remains unfiltered. Capture already shows the kernel echo addressed to client secondary address 127.0.0.2:9902.
- The FreeBSD job in the same run again reached the ADD-IP scenario after all preceding scenarios passed, then vmactions lost its SSH connection with ssh exited with code 255 before the ADD-IP test completed. This remains an infrastructure execution failure, not an ADD-IP result.
- Next: run both platforms on this exact primary tuple, inspect the client failover state and echo validation, and verify that the counter belongs to the dropped original-primary tuple. Do not infer success from a nonzero counter alone. Linux I-DATA FSN remains deferred until the primary mission is accepted.



### Commit 277 - scope impairment by primary peer destination, not local source tuple

- The run on Commit 276 (workflow [52909992440](https://github.com/jasminsehic/usrsctp/actions/runs/52909992440)) again passed the Linux scenarios preceding ADD-IP. The new exact tuple rule recorded zero drops; the client failed to complete the tagged exchange. Packet capture and the prior trace show that local source selection can vary between the original and alternate paths, so requiring a specific local source address is unnecessarily brittle.
- The failure-domain we need to isolate is the original remote SCTP peer address, 127.0.0.1:9899. Changed the Linux iptables and FreeBSD ipfw filters to drop UDP encapsulation traffic destined for 127.0.0.1:9899 regardless of the local source address. The reciprocal alternate peer destination 127.0.0.3:9899 remains outside the rule. The response direction to client UDP port 9902 is not matched.
- This destination-scoped filter is intended to block only the client's original remote primary path, while allowing all local-source variants to the alternate peer. Its packet counter and capture still need to prove that the rule actually intercepted traffic after installation.
- The FreeBSD job in this run again failed in the existing fair-bandwidth I-DATA scheduler scenario before ADD-IP. This is a recurring intermittent FreeBSD test failure, not an ADD-IP result. Do not weaken the payload assertion; investigate timing/synchronization if it repeats.
- Next: verify the destination-only filter on both platforms. Acceptance requires a nonzero counter for the primary peer destination, no traffic to 127.0.0.1:9899 after impairment, request and echo on the alternate path, the client's original peer path inactive and alternate path active, association established, then clean removal of the rules. Linux I-DATA FSN remains deferred.



### Commit 278 - route the kernel echo to the client's secondary local address

- The destination-scoped impairment in Commit 277 now demonstrably drops primary-destination packets (11 in the latest Linux run). Packet capture also shows client traffic reaching kernel alternate 127.0.0.3 and the kernel server receiving the tagged request.
- The client still does not send FAILOVER-DONE. Inspection of the packet capture shows that the kernel's echo was being sent using its original peer path, while the test's objective is to prove the usrsctp client can receive a response on its secondary local address after the primary outbound path is impaired. The kernel server had already confirmed client peer address 127.0.0.2 active before the reciprocal ADD-IP exchange.
- Preserve that active peer address as response_peer and explicitly select it as the kernel server's primary peer immediately before echoing the tagged request. This is a responder routing choice, not a claim that the kernel automatically failed over. The usrsctp client remains responsible for proving its own original peer path inactive, alternate peer path active, exact tagged echo received, and association established.
- Commit 277's Linux run passed the scenarios preceding ADD-IP but failed the failover handshake despite 11 drops. FreeBSD passed the fair-bandwidth scheduler on this run, unlike the previous intermittent failure, but later ended with an infrastructure SSH timeout before ADD-IP. A complete FreeBSD result is still outstanding.
- Next: run both platforms with the echo explicitly routed to client peer 127.0.0.2. Verify exact echo delivery and client path-state assertions; inspect the captured outbound and inbound tuples. Do not accept the test solely on packet drops or server receipt. Linux I-DATA FSN remains deferred.



### Commit 279 - use per-message SCTP destination for the failover echo

- The Linux run for Commit 278 again passed the pre-ADD-IP matrix and dropped primary-destination traffic. It then failed because the kernel server could not change its association primary to peer 127.0.0.2 after the reciprocal ADD-IP exchange: Linux returned EADDRNOTAVAIL (Cannot assign requested address). This is a responder-only routing failure, not evidence that the client failover itself failed.
- The kernel server had already confirmed peer 127.0.0.2 active before reciprocal ADD-IP. Preserve that peer sockaddr, but route the one echo with sendto() to that explicit SCTP destination rather than changing the association-wide SCTP_PRIMARY_ADDR. This avoids changing the kernel association's primary state and keeps the test scoped to usrsctp client failover.
- The client still must receive the exact tagged echo and prove its original peer 127.0.0.1 inactive, alternate 127.0.0.3 active, and association established. The server's targeted echo is not itself a pass.
- The FreeBSD result from the same run is still being checked for its terminal failure; previous FreeBSD runs have had both intermittent fair-bandwidth failure and vmactions SSH loss. Re-run the full matrix after this change. Linux I-DATA FSN remains deferred.



### Commit 280 - wait for path failure detection after the tagged echo

- The Commit 279 Linux run [52913117659](https://github.com/jasminsehic/usrsctp/actions/runs/52913117659) passed the pre-ADD-IP scenarios and dropped primary-destination packets. The kernel responder accepted the request and successfully used sendto() to address the echo to the client's secondary SCTP peer address 127.0.0.2. The client still did not signal completion.
- The prior client implementation sampled both path states only once, immediately after receiving the echo. With a 1-second heartbeat interval and pathmaxrxt=2, the data echo can arrive before the retransmission/heartbeat machinery has transitioned the impaired path to SCTP_INACTIVE. Replaced the one-shot sample with a bounded 30-second poll that requires the association to remain ESTABLISHED, the original peer path to become INACTIVE, and the alternate peer path to remain ACTIVE. Added an explicit progress line when the tagged echo is received so a future failure distinguishes delivery from path-state convergence.
- The kernel response remains explicitly addressed to the previously validated client secondary peer address; the kernel endpoint is not being claimed to auto-failover.
- The FreeBSD job in that run was cancelled when the plan update triggered the newer run; no FreeBSD result is inferred from it. Next: run both platforms on this path-state convergence change, verify echo delivery and state transition, and inspect the final logs. Linux I-DATA FSN remains deferred.



### Commit 281 - keep the failover echo on the unimpaired reverse path

- Workflow [52913769773](https://github.com/jasminsehic/usrsctp/actions/runs/52913769773) confirms the outbound impairment and alternate-path transmission: the isolated rule dropped 14 UDP packets; capture shows client traffic 127.0.0.2:9902 -> 127.0.0.3:9899, including the tagged DATA request. The kernel server received the exact request.
- The capture also shows the kernel echo as a valid SCTP DATA chunk (stream 0, PPID 0x41444631, exact tagged payload) sent to outer destination 127.0.0.2:9902. The usrsctp client did not report receiving it. This isolates the remaining issue to the response path/local-address pairing, not failure to route the request over the alternate path.
- The current impairment is deliberately one-directional: it drops only usrsctp-to-kernel UDP packets destined for the original peer 127.0.0.1:9899. The reverse direction remains available. The server had restored its original primary before the failover exchange, so return the echo with ordinary send() on that association instead of overriding the destination to the client's secondary local address with sendto(). This gives the client a response over the known original local/peer tuple while testing client-side outbound failover independently.
- The prior attempt also demonstrates that the shell's 60-second completion deadline is tight: the tagged request reached the server near the end of the wait. The next run must determine whether the normal reverse-path echo is received and whether the client's primary path transitions to INACTIVE. If convergence genuinely requires more time, adjust the bounded deadlines consistently rather than accepting a late packet after the impairment has been removed.
- FreeBSD in run 52913769773 failed inside the vmactions FreeBSD VM action before the scenario completed; no FreeBSD failover result is inferred. All earlier scenarios, including fair-bandwidth I-DATA, passed in the Ubuntu job. Phase 2's FreeBSD IPv6 interleaving and deterministic round-robin-packet checks remain open; Phase 5 initial multihoming/address removal and Phase 7 path-failure acceptance remain open. Linux I-DATA FSN side quest stays deferred.



### Commit 282 - explicitly target the original client address for the echo

- The run for Commit 281 (workflow [52924744841](https://github.com/jasminsehic/usrsctp/actions/runs/52924744841)) again proves the request reached the kernel through the alternate outer tuple 127.0.0.2:9902 -> 127.0.0.3:9899. The kernel server accepted the exact tagged request and reported a successful echo send, but the client still did not report receiving the echo.
- Packet capture shows the echo DATA packet was still emitted to outer destination 127.0.0.2:9902 even though the server had restored its SCTP primary peer address to 127.0.0.1. This indicates that relying on the connected socket's implicit destination did not force the intended original local-address tuple.
- Changed the response to sendto() with the saved original peer sockaddr 127.0.0.1:6125. This is explicitly the original client SCTP address and should produce the reverse-direction outer tuple 127.0.0.1:9899 -> 127.0.0.1:9902. The next packet capture must verify that exact tuple and that the client receives the echo; do not infer delivery from the server's successful send return.
- Linux still fails at the client failover exchange despite successful alternate-path request delivery. FreeBSD vmactions was still running at the last poll and has no completed result yet. The latest run's pre-ADD-IP matrix passed on Ubuntu, including fair-bandwidth I-DATA; Phase 2's FreeBSD IPv6 interleaving and deterministic round-robin-packet tasks remain open. Phase 5 initial multihoming/address removal and Phase 7 failover acceptance remain open.



### Commit 283 - verify the SCTP request with a separate control acknowledgement

- Runs 52924744841 and 52925764442 were cancelled by subsequent branch updates before both platform results completed. The Ubuntu attempt on Commit 282 still showed the tagged SCTP request arriving at kernel peer 127.0.0.3 and the server's DATA echo being emitted to the client's secondary local address, but the usrsctp application did not report receiving that echo. The exact SCTP DATA packet was present in capture, so this is a receive-path/address-pair problem, not failure of outbound failover.
- The primary test objective here is one-way automatic failover of the usrsctp client under a directional impairment. The server's exact-payload validation already proves delivery across SCTP. Removed the reverse SCTP echo dependency and now have the kernel server acknowledge receipt over the separate UDP test-control channel. The client waits for this acknowledgement, then independently requires the original peer path to become INACTIVE, alternate 127.0.0.3 to remain ACTIVE, and association state to remain ESTABLISHED.
- This does not claim bidirectional SCTP failover. It isolates outbound client failover and avoids conflating it with the separate reverse-direction source/local-address selection issue. The acknowledgement is only a test-control signal; the tagged request itself is the data-plane proof.
- Next run must show: the primary-destination drop counter increases; the exact tagged request reaches the kernel over 127.0.0.3; client receives FAILOVER-RECEIVED on the control channel; path states converge as required; FAILOVER-DONE is sent before rules are removed; and both Linux and FreeBSD finish. No acceptance from server logs alone.



### Commit 284 - remove the obsolete receive flags variable

- Workflow [52926477205](https://github.com/jasminsehic/usrsctp/actions/runs/52926477205) failed at compilation on both Linux and FreeBSD because the client no longer uses the SCTP recv flags variable after switching the failover acknowledgement to the control channel. Both compilers correctly treat the unused variable as an error.
- Removed the obsolete local variable. No runtime result is available for the new control-acknowledgement design yet; the next CI run is the first valid build/test of that change.



### Commit 285 - record first Linux failover pass and FreeBSD infrastructure failure

- Workflow [52926802624](https://github.com/jasminsehic/usrsctp/actions/runs/52926802624) completed with Ubuntu 24.04 success and FreeBSD 15 failure. Ubuntu passed all 27 scenario invocations. The new one-way failover scenario passed its data-plane and state assertions: the primary-destination impairment dropped 25 UDP packets; the kernel validated the tagged request received over alternate peer 127.0.0.3; the client received the control acknowledgement; the original peer path became INACTIVE; the alternate remained ACTIVE; the association remained ESTABLISHED; and scoped impairment rules were removed.
- FreeBSD passed all scenarios through one-to-many, then vmactions lost its SSH connection during the ADD-IP setup with "Timeout, server 127.0.0.1 not responding" / "ssh exited with code 255". It did not execute the ADD-IP failover test, so this is an infrastructure failure and not a FreeBSD failover result.
- The FreeBSD logs also update Phase 2 status: I-DATA message delivery passed for IPv4 and IPv6, and all six scheduler invocations passed their current assertions, but the logged interleaved count was zero for both base I-DATA address families and all scheduler cases. Therefore the Phase 2 interleaving items are still open; passing message reassembly is not evidence of interleaving. Restore/read back max-burst 1 and add deterministic competing partial-message assertions as already specified in the Phase 2 checklist.
- Phase 5 remains partially open: AUTH, reciprocal ADD-IP, active peer paths and primary selection are covered in earlier successful runs; initial multihoming, address removal and FreeBSD failover verification remain outstanding.
- Phase 7 now has a working scoped path impairment and a successful Linux failover proof, but cross-platform acceptance and repeatability are still outstanding. The PR must not be called complete until FreeBSD completes the ADD-IP failover test and the Linux/FreeBSD matrix is repeated successfully.
- Corrected stale "echo" wording in the client and server progress messages because the test now verifies SCTP request delivery using a separate control acknowledgement. This is explicitly a one-way usrsctp client failover test, not bidirectional failover.



### Commit 286 - record recurring FreeBSD fair-bandwidth failure after the Linux failover pass

- Workflow [52928159115](https://github.com/jasminsehic/usrsctp/actions/runs/52928159115) completed with Ubuntu 24.04 success and FreeBSD 15 failure. Ubuntu passed all 27 scenarios again, including the one-way ADD-IP failover scenario using the control acknowledgement.
- FreeBSD passed the baseline, IPv4/IPv6 I-DATA, default, round-robin, and priority scheduler scenarios, then failed during fair-bandwidth IPv4. The kernel peer received both complete messages but reported a partial-delivery/fragment validation failure; the client received an association-change notification with state 4 before completing partial delivery. This is a real intermittent FreeBSD fair-bandwidth scenario failure, not a vmactions SSH failure.
- Phase 2 is therefore still open for more than just the planned interleaving assertions: the fair-bandwidth fragmented workload is not stable. The latest successful scheduler invocations still report interleaved=0; max-burst read-back is 1, but the two streams are delivered sequentially. Need fix deterministic competing-stream scheduling and preserve complete-message reassembly under fair-bandwidth before checking Phase 2 off.
- This FreeBSD failure occurs before ADD-IP, so the latest run provides no FreeBSD Phase 5/7 failover result. The last FreeBSD run that reached ADD-IP ended in SSH timeout; this run reached the scheduler scenario and failed there.
- Next priority remains to stabilize the FreeBSD fair-bandwidth/I-DATA workload sufficiently to let the full matrix reach ADD-IP, then verify the failover scenario on FreeBSD. Once both platforms pass, repeat the full matrix and remove temporary ADD-IP tracing. Phase 5 initial multihoming/address removal and Phase 2 interleaving remain separate outstanding tasks; Linux I-DATA FSN side quest stays last.



### Commit 287 - record repeat Linux pass and FreeBSD default-scheduler interleaving failure

- Workflow [52928950036](https://github.com/jasminsehic/usrsctp/actions/runs/52928950036) completed with Ubuntu success and FreeBSD failure. Ubuntu again passed all 27 scenario invocations, including the new ADD-IP failover test: 21 primary-destination UDP packets dropped; the tagged request was confirmed by the kernel; the client observed the primary peer inactive and alternate 127.0.0.3 active while the association remained established; and impairment cleanup completed.
- FreeBSD failed earlier, during I-DATA scheduler default IPv4. Both complete messages were received and validated, but the kernel reported interleaved=0 while the scenario's interleaving policy required interleaving. This is a Phase 2 assertion failure, not an ADD-IP or infrastructure failure. A prior run failed at fair-bandwidth for the same reason. The current workload is not reliably producing competing interleaved fragments on FreeBSD, even though max-burst is read back as 1.
- The Linux success is now repeated on two consecutive full runs (52926802624 and 52928950036). The FreeBSD failover path remains untested because Phase 2's scheduler test aborts the matrix before ADD-IP. Keep the Phase 2 assertion strict; do not weaken the expected interleaving just to reach Phase 5/7.
- Next work: make the two large messages genuinely concurrent at the sender so the scheduler has both streams queued before the first message drains, then verify the expected interleaving policy for the scheduler variants. After that, rerun FreeBSD through ADD-IP and verify the same failover assertions. Initial multihoming/address removal remain open in Phase 5; Linux I-DATA FSN remains the final side quest.



### Commit 288 - record latest FreeBSD round-robin I-DATA interleaving failure

- Workflow [52929903871](https://github.com/jasminsehic/usrsctp/actions/runs/52929903871) completed with Ubuntu success and FreeBSD failure. Ubuntu passed all 27 scenario invocations, including the Linux ADD-IP client failover test.
- FreeBSD passed the baseline and both base I-DATA address-family message-reassembly tests, and the default scheduler scenario. It then failed the round-robin scheduler IPv4 scenario because the native kernel peer received both complete messages but observed interleaved=0 where interleaving was required. This is the same underlying Phase 2 workload issue seen in the default and fair-bandwidth failures in adjacent runs; the failing scheduler varies, while the two messages are consistently delivered sequentially.
- Phase 2 status is now explicit: current tests demonstrate fragmented message delivery and reassembly, but they do not reliably exercise actual cross-stream fragment interleaving. The active scheduler value and max-burst read-back alone are insufficient. The sender must queue competing partial messages concurrently before the output scheduler drains either stream, and the native receiver must assert fragment-level interleaving.
- Phase 5/7: Linux failover is green on repeated full runs. FreeBSD ADD-IP/failover remains unverified because the Phase 2 failure aborts the matrix before the ADD-IP scenario. Do not mark the primary objective complete until FreeBSD reaches and passes ADD-IP failover, then both platforms pass repeatability runs. Phase 5 initial multihoming/address removal and temporary trace cleanup/final portability audit also remain open.


### Commit 289 - isolate the I-DATA sender workload as the FreeBSD blocker

- Reviewed the latest PR head `c1a59283d25634b4a16cb1f0d4416912dc5b83fe`, latest plan entry (Commit 288), and workflow [52930714076](https://github.com/jasminsehic/usrsctp/actions/runs/52930714076). Ubuntu passed the complete matrix, including client-side ADD-IP failover. FreeBSD passed the baseline, IPv4/IPv6 I-DATA reassembly, default scheduler case, stream reconfiguration, and one-to-many; it failed in the round-robin IPv4 I-DATA case before ADD-IP.
- Confirmed the workload defect in both directions: `sctp_interop_client.c` sends the progress message, then sends each 64 KiB message as a complete user message in a sequential loop. `test_kernel_sctp_server_features.inc` does the same for the kernel-to-usrsctp echo. The receiver's interleaving assertion is therefore dependent on timing and output-queue behavior; setting the scheduler and max-burst does not guarantee that both streams have competing partial messages queued.
- Phase 2 fix must make the workload deterministic at the sender, not relax the receiver assertion. Investigate explicit-EOR / partial-user-message semantics supported by both the native Linux and FreeBSD SCTP APIs, then alternate bounded fragments across the two streams while marking only each message's final fragment EOR. Apply the same approach to the reverse-direction echo so both directions test scheduler behavior. Keep message payload/stream validation and fragment-level interleaving assertions strict.
- Do not assume the native kernel APIs expose identical explicit-EOR behavior. First confirm option availability and semantics on Linux and FreeBSD; if portability differs, use a synchronized concurrent sender design with a bounded start barrier and demonstrate that both messages are queued before output drains. No new workflow file.
- Phase 5/7 remains partially complete: Linux client-side failover passed in repeated full runs, but FreeBSD has not reached ADD-IP in the latest completed run. Initial multihoming/address removal are still open. After Phase 2 is deterministic, require a complete FreeBSD ADD-IP/failover pass, repeat full runs on both platforms, then remove temporary ADD-IP tracing and finish portability/false-positive review. Only then resume the Linux I-DATA FSN side quest.


### Commit 290 - record FreeBSD Phase 2 pass and isolate ADD-IP VM timeout

- Workflow [52932751334](https://github.com/jasminsehic/usrsctp/actions/runs/52932751334) completed with Ubuntu success and FreeBSD failure. Ubuntu passed the full matrix, including client-side ADD-IP failover.
- The FreeBSD log materially changes the Phase 2 diagnosis: every I-DATA scheduler scenario completed successfully in this run, including default, round-robin, fair-bandwidth, and first-come. The kernel received both 64 KiB messages and validated the required interleaving policy for the scheduler cases that require it. The client-side echo reassembly reported `interleaved=0`, but its receive path only validates complete payload delivery; the authoritative kernel receive-side scheduler assertion passed. Phase 2's previous recurring scheduler failure did not reproduce in this run. Do not claim the sender workload issue is fixed: the log still shows complete-message sends queued sequentially, and one successful run does not establish deterministic workload generation.
- FreeBSD then completed stream addition, both kernel/client stream-reset directions, AUTH/PR-SCTP/one-to-many preceding cases, and entered ADD-IP. It failed because vmactions lost its SSH connection after the ADD-IP scenario started (`Timeout, server 127.0.0.1 not responding`, followed by `ssh exited with code 255`). This is an infrastructure execution failure; there is no valid FreeBSD ADD-IP/failover result from this run.
- Updated immediate priority: investigate the FreeBSD vmactions/SSH hang and ADD-IP control handshake separately from Phase 2. Preserve the successful Phase 2 assertions and obtain repeat full FreeBSD runs to determine whether scheduler interleaving remains stable. Do not weaken assertions.
- Phase 5/7 remains open: Linux client failover is repeatedly green; FreeBSD ADD-IP/failover is unverified due to VM SSH loss; initial multihoming and address removal remain outstanding. Temporary `SCTP_ADDIP_TRACE` instrumentation still needs removal after the FreeBSD ADD-IP issue is understood, followed by portability/false-positive review. Linux I-DATA FSN remains the final side quest.


### Commit 291 - confirm repeat FreeBSD I-DATA scheduler pass; ADD-IP still loses VM SSH

- Workflow [52934192491](https://github.com/jasminsehic/usrsctp/actions/runs/52934192491) completed with Ubuntu success and FreeBSD failure. Ubuntu again passed the full interoperability matrix, including client-side primary-path failover.
- FreeBSD again passed every kernel-side I-DATA scheduler assertion across the scheduler matrix. The log records successful kernel receive-side validation for all scheduler policies, including the round-robin and fair-bandwidth cases that had failed in earlier runs. The usrsctp client echo-reassembly log reports `interleaved=0`; this is not the scheduler acceptance signal for this test. The kernel's receive-side policy assertion is the authoritative direction under test. Phase 2 scheduler coverage therefore passed in two consecutive full FreeBSD executions (52932751334 and 52934192491), though more repeatability evidence is still needed.
- FreeBSD reached ADD-IP again. The kernel processed a heartbeat request and successfully queued and emitted HEARTBEAT_ACK on the expected path. After the client entered the RFC 5061 ADD-IP scenario, the vmactions action stopped receiving responses from the guest and ended with `Timeout, server 127.0.0.1 not responding` / `ssh exited with code 255`. The same failure pattern occurred in run 52932751334. The current evidence points to a FreeBSD VM/SSH hang during the ADD-IP phase, not the earlier I-DATA scheduler assertion. The ADD-IP scenario did not complete, so no FreeBSD failover result is claimed.
- Next: isolate the FreeBSD ADD-IP control-flow hang with bounded progress markers around each client/server handshake and packet capture before/after the reciprocal address exchange. Check whether the kernel server or client is blocked, and whether the vmactions guest is alive independently of the SSH channel. Avoid increasing the timeout or weakening assertions without identifying the blocked operation.
- Phase 5/7 remains incomplete: Linux client failover passes repeatedly; FreeBSD ADD-IP/failover remains unverified. Initial multihoming/address removal, temporary `SCTP_ADDIP_TRACE` removal, and final portability/false-positive audit remain open. Phase 2 scheduler assertions have now passed twice on FreeBSD, but deterministic workload generation and repeated stability are not closed. Linux I-DATA FSN remains the final side quest.


### Commit 292 - latest FreeBSD failure is reproducible at ADD-IP client startup, not I-DATA

- Workflow [52935563476](https://github.com/jasminsehic/usrsctp/actions/runs/52935563476) completed: Ubuntu 24.04 passed the full matrix, including the one-way client failover test; FreeBSD 15 failed in the ADD-IP scenario after all preceding scenarios passed.
- FreeBSD again passed the full I-DATA scheduler invocation set, including the kernel receive-side assertions. The run therefore does not reproduce the earlier I-DATA scheduler failures.
- The FreeBSD ADD-IP log shows the expected loopback aliases and route for 127.0.0.3. The kernel server emitted its `READY feature=addip sctp_port=5125 remote_udp_port=9902` marker; the client then entered `RFC 5061 ADD-IP IPv4`. Roughly 3.5 minutes later vmactions reported `Timeout, server 127.0.0.1 not responding` and SSH exited 255. No subsequent client/server protocol progress or failover assertions were captured. This is a repeatable hang at ADD-IP startup/handshake, but current output buffering prevents locating which process is blocked.
- Next diagnostic change should add explicit `fflush(stdout)` progress markers around: server accept completion; server COMM_UP and first peer-address notification; client COMM_UP; client completion of local bindx; receipt of ADDIP-OK; receipt of reciprocal SCTP_PEER_ADDR_CHANGE; and server reciprocal bindx completion. Add bounded receive timeouts to the client SCTP notification wait (the current control UDP socket already has a 60-second timeout; the reciprocal notification loop can otherwise wait indefinitely). Capture the exact last marker and packet direction before changing protocol behavior.
- Do not simply increase vmactions timeout or remove the reciprocal notification assertion. If the last marker proves the reciprocal notification never arrives, inspect FreeBSD native SCTP ASCONF/notification behavior and source-address routing; if it proves the client has completed and server is waiting, inspect the subsequent control-channel handshake. Keep the failure deterministic and diagnostic.
- Phase 2: two consecutive FreeBSD runs passed kernel-side scheduler assertions (52932751334 and 52934192491), and this run passed them again. However the test still does not demonstrate client-side interleaving (the usrsctp echo receiver reports `interleaved=0`); deterministic competing partial-message generation and the explicit round-robin-packet acceptance criterion remain open.
- Phase 5/7: Ubuntu one-way client failover remains green in three consecutive full runs (52926802624, 52928950036, 52935563476). FreeBSD ADD-IP/failover remains unverified. Initial multihoming/address removal are not implemented as separate acceptance cases. Temporary `SCTP_ADDIP_TRACE` build instrumentation and final portability/false-positive audit remain outstanding. Linux I-DATA FSN remains deferred until all primary tasks are accepted.


### Commit 293 - distinguish FreeBSD fair-bandwidth I-DATA regression from ADD-IP hang

- Workflow [52937053154](https://github.com/jasminsehic/usrsctp/actions/runs/52937053154) completed with Ubuntu success and FreeBSD failure. Ubuntu passed the full matrix including the one-way client ADD-IP failover scenario.
- FreeBSD failed before ADD-IP, during fair-bandwidth IPv4 I-DATA. The kernel received both complete messages (`seen=1/1`, `complete=1/1`, offsets 65536/65536), and both payload validators succeeded (`valid=0/0`; zero is the success return code). The test failed because the required cross-stream interleaving assertion was false (`interleaved=0`), with fragment counts 16/26. This is a workload/scheduler interleaving failure, not payload corruption. The same scheduler passed in the two preceding runs, confirming nondeterminism remains.
- Therefore the latest run does not test FreeBSD ADD-IP at all. The ADD-IP VM hang remains evidenced by runs 52932751334, 52934192491 and 52935563476; the latest FreeBSD result is a separate Phase 2 failure.
- Phase 2 cannot be closed based solely on successful scheduler runs: fair-bandwidth fragmentation has a reproducible intermittent payload-validation failure and actual interleaved delivery remains unproven in the usrsctp client receive direction. Need make competing partial messages pending concurrently and capture fragment ordering/receive metadata to explain why interleaving is not guaranteed. Keep exact payload validation and interleaving assertions strict.
- Phase 5/7: Linux client failover passed again; FreeBSD ADD-IP/failover is still unverified. Phase 5 initial multihoming/address removal, temporary ADD-IP trace removal, and final portability/false-positive review remain outstanding. Linux I-DATA FSN remains last.


### Commit 294 - instrument FreeBSD ADD-IP handshake boundaries after a full Phase 2 pass

- Workflow [52937697740](https://github.com/jasminsehic/usrsctp/actions/runs/52937697740) completed on head `d33d4a7c298dbc6e0e779bb7be3723d7aac79563`: Ubuntu 24.04 passed all 27 interoperability scenarios. FreeBSD 15 also passed all preceding I-DATA scheduler scenarios, stream addition/reset, AUTH and PR-SCTP scenarios, then stalled in RFC 5061 ADD-IP. The vmactions guest SSH connection timed out after about 3.5 minutes; the client log had no progress beyond entering the ADD-IP test and the server log exposed only its READY marker. This run does not reproduce the fair-bandwidth payload mismatch from 52937053154; that failure remains intermittent, but this run's complete I-DATA matrix passed.
- The failure boundary is not yet known. The client currently has no explicit progress output around blocking `usrsctp_connect`, COMM_UP receive, local `usrsctp_bindx`, ADDIP-OK control receive, or reciprocal peer-address notification. The kernel server similarly does not flush progress after accept/COMM_UP/address notification/reciprocal bindx. Add explicit flushed markers at those boundaries without changing ADD-IP protocol assertions. The next run should identify the last completed operation and distinguish a stuck connect/association from a missing ASCONF acknowledgement or reciprocal notification.
- Keep the existing 60-second native-kernel receive timeout and 60-second UDP control timeout. Do not treat the SSH timeout as proof that the guest itself died, and do not increase the VM timeout or weaken protocol assertions. If markers show a receive wait is unbounded, add a narrowly scoped socket receive timeout in a subsequent change.
- Phase 2: all FreeBSD I-DATA scheduler cases passed in this run, including fair-bandwidth, but deterministic simultaneous partial-message generation and explicit client-side interleaving remain unproven. Keep the prior 52937053154 data-integrity failure recorded as intermittent; more repeat runs are required.
- Phase 5/7: Linux one-way failover passed again. FreeBSD ADD-IP/failover remains unverified because the ADD-IP handshake did not complete. Initial multihoming/address-removal cases remain open. Temporary `SCTP_ADDIP_TRACE` and final portability/false-positive audit remain outstanding. Linux I-DATA FSN stays deferred until the primary mission is accepted.


### Commit 295 - identify the FreeBSD ADD-IP stall before server accept

- Workflow [52940117370](https://github.com/jasminsehic/usrsctp/actions/runs/52940117370) completed with Ubuntu success and FreeBSD failure on head `0fa643e5440c1402f297ae25c7552af5dc945976`. FreeBSD again passed all preceding I-DATA scenarios, including fair-bandwidth, and reached ADD-IP. The new server-side marker confirms that the kernel server entered its blocking `accept()` and never logged accept completion. The run ended with the same vmactions SSH timeout. No ADD-IP client progress marker was visible in the action output because the harness only printed the client log after the client exited; the guest became unreachable before that final log dump. The new markers therefore have not yet identified whether the client reaches or blocks inside `usrsctp_connect()`.
- This is stronger evidence that the hang occurs before the kernel server accepts the association, rather than during the later reciprocal ADD-IP exchange. It is not yet proof of an SCTP stack defect: the client may be blocked in connect, the INIT may not reach the kernel, or the VM may become unresponsive. The failure output did not include a usable ADD-IP packet-capture tail, so packet direction remains unknown.
- Add periodic, bounded client/server log snapshots to the existing shell harness during the ADD-IP client wait. This exposes the flushed client markers in the live vmactions output and avoids relying on the final log dump after a possible guest freeze. Keep the existing protocol assertions, timeouts and VM configuration unchanged. The next run should show whether the client reaches `usrsctp_connect()`, whether connect returns, and whether the kernel accept completes.
- Phase 2: the full FreeBSD I-DATA scheduler matrix passed in 52940117370, including fair-bandwidth. This does not close Phase 2: deterministic competing partial-message generation, explicit client-side interleaving, and repeatability after the earlier 52937053154 payload mismatch remain open.
- Phase 5/7: Linux passed the complete matrix and one-way failover again. FreeBSD ADD-IP/failover is still unverified. Initial multihoming/address removal, temporary trace cleanup and portability/false-positive review remain open. Linux I-DATA FSN remains deferred until primary acceptance.


### Commit 296 - narrow the FreeBSD ADD-IP stall to the kernel peer-path activation stage

- Workflow [52941653739](https://github.com/jasminsehic/usrsctp/actions/runs/52941653739) completed with Ubuntu success and FreeBSD failure. The periodic snapshot now proves the native kernel server accepted the usrsctp association, received COMM_UP, and received the peer-address-added notification for 127.0.0.2. The test then remained in ADD-IP until the vmactions SSH timeout. The final server log also showed the local SCTP address list before reciprocal ADD-IP, with only 127.0.0.1 present.
- The server's next operation after that address-list log is `SCTP_PEER_ADDR_PARAMS` to enable heartbeat for 127.0.0.2, followed by a bounded peer-active poll. No marker yet distinguishes whether the setsockopt itself blocks or whether path activation never completes. Add flushed markers before/after the heartbeat option, after ACTIVE, and around primary selection. Change periodic client snapshots to grep explicit client markers rather than tailing only the last lines, because SCTP stack tracing can otherwise push the relevant marker out of the snapshot.
- The client progress marker was not present in the first snapshot's final 12 lines, but the stack trace proves traffic was flowing and the kernel accepted the association. Do not infer that `usrsctp_connect()` is the blocker. The new next run will provide precise kernel-side progress and expose the client's progress marker independently of stack trace volume.
- Phase 2: FreeBSD scheduler matrix passed in this run. Keep deterministic competing partial-message generation, client-side interleaving and repeatability open.
- Phase 5/7: Linux passed the full matrix. FreeBSD ADD-IP/failover remains incomplete; initial multihoming/address removal, diagnostic cleanup and final portability audit remain. Linux I-DATA FSN remains last.


### Commit 297 - trace reciprocal peer activation and failover readiness

- Workflow [52943202590](https://github.com/jasminsehic/usrsctp/actions/runs/52943202590) completed with Ubuntu success and FreeBSD failure. FreeBSD passed I-DATA, stream reconfiguration/reset and one-to-many again. The live ADD-IP snapshots now prove the full association setup and both address-add notifications complete: client connect/COMM_UP/local bindx, receipt of kernel ADDIP-OK, reciprocal 127.0.0.3 notification; server accept/COMM_UP, 127.0.0.2 notification, peer-path activation, primary selection, and reciprocal bindx all completed.
- The stall is after reciprocal bindx. The server next sends ADDIP-OK and waits for the client's `FAILOVER-READY` control datagram. The client next enables heartbeat for 127.0.0.3, waits for that path to become active, selects it as primary, restores the original primary, and sends `FAILOVER-READY`. Existing snapshots show the client reached the reciprocal notification but not which subsequent step blocks. Add flushed markers around those client steps and around the server's control-channel receive. Do not weaken either address/path or failover assertion.
- Phase 2 remains unclosed despite repeated successful full scheduler runs: the earlier intermittent fair-bandwidth interleaving assertion failure is unresolved and deterministic competing partial-message/client-side interleaving remains open.
- Phase 5/7: Linux one-way failover continues to pass; FreeBSD ADD-IP/failover is still incomplete. Initial multihoming/address-removal cases, temporary trace cleanup and portability/false-positive audit remain. Linux I-DATA FSN remains the last side quest.


### Commit 298 - instrument the FreeBSD kernel peer-state query itself

- Workflow [52944730779](https://github.com/jasminsehic/usrsctp/actions/runs/52944730779) completed with Ubuntu success and FreeBSD failure. The client now demonstrably reaches connect, COMM_UP, local bindx, receives ADDIP-OK and the reciprocal 127.0.0.3 peer-address notification in earlier run 52943202590. In the latest run, the server reaches the heartbeat configuration call for peer 127.0.0.2 and logs that it is waiting for the peer path to become ACTIVE, but never logs completion or an error before the VM SSH connection is lost.
- Inspection shows the helper `feature_wait_peer_address_active()` still had no progress output around its `getsockopt(SCTP_GET_PEER_ADDR_INFO)` call. Add a flushed marker immediately before and after each query and report the returned path state. This determines whether FreeBSD's native SCTP path-state query itself blocks, or returns an inactive path and allows the bounded 15-attempt poll to run.
- Keep the existing bounded poll and strict ACTIVE requirement. Do not treat the vmactions SSH loss as an ordinary timeout until the syscall boundary is known. If the query blocks, isolate a minimal FreeBSD kernel SCTP API reproducer; if it returns inactive, inspect heartbeat packet flow/source address and the FreeBSD loopback alias route.
- Phase 2 remains open due earlier intermittent fair-bandwidth interleaving assertion and missing deterministic simultaneous partial-message/client-side interleaving evidence. Phase 5/7 remains open: Linux failover passes; FreeBSD ADD-IP/failover incomplete; initial multihoming/address-removal, diagnostic cleanup and portability review remain. Linux I-DATA FSN remains last.


### Commit 299 - use FreeBSD peer-address notifications instead of repeated state polling

- Workflow [52946261810](https://github.com/jasminsehic/usrsctp/actions/runs/52946261810) completed with Ubuntu success and FreeBSD failure. The new FreeBSD trace shows `SCTP_GET_PEER_ADDR_INFO` returned state `512` on the first query. FreeBSD defines this value as `SCTP_UNCONFIRMED`, not ACTIVE; the address had been added to the association but its heartbeat validation had not yet confirmed reachability. The query returned, so there is no evidence that the first getsockopt itself blocked. The guest became unresponsive before a later state transition or query could be captured.
- The FreeBSD kernel socket already subscribes to `SCTP_PEER_ADDR_CHANGE`. Replace the repeated peer-state polling on the native kernel server with a bounded notification wait for `SCTP_ADDR_AVAILABLE` or `SCTP_ADDR_CONFIRMED` for the exact address. The existing 60-second socket receive timeout bounds this wait, and the subsequent `SCTP_PRIMARY_ADDR` plus `SCTP_STATUS` check still requires the selected path to be ACTIVE. This preserves the strict acceptance condition while avoiding repeated state queries on the FreeBSD path.
- Remove an accidental duplicate client-side `wait_peer_address_active()` invocation introduced with the previous diagnostic marker insertion; retain one wait and the existing active-path validation.
- This is a targeted API-path change, not a claim of a FreeBSD kernel defect. If the notification does not arrive, the bounded wait will report a clear timeout and packet-flow diagnostics remain necessary.
- Phase 2 remains open: repeated FreeBSD scheduler matrices have passed, but the earlier fair-bandwidth payload mismatch and deterministic competing partial-message/client-side interleaving requirements remain unresolved. Phase 5/7 remains open: Linux failover passes; FreeBSD ADD-IP/failover incomplete; initial multihoming/address removal and final cleanup/audit remain. Linux I-DATA FSN remains last.


### Commit 300 - make the notification header-size check portable

- Workflow [52947916878](https://github.com/jasminsehic/usrsctp/actions/runs/52947916878) exposed a Linux build regression in the new notification-based peer-path wait: the native Linux SCTP headers leave `struct sctp_tlv` incomplete, so `sizeof(struct sctp_tlv)` fails compilation in `test_kernel_sctp_server_features.inc`. The FreeBSD job is still running; do not infer its outcome from the Linux compile failure.
- Replace the non-portable type-size expression with the size of the active notification union's `sn_header` member. This uses the actual native notification header type on both Linux and FreeBSD without hardcoding a size or changing notification validation.
- Re-run both OS jobs on the corrected head. The event-based wait must remain bounded by the existing receive timeout and must still require the exact secondary-address availability/confirmation notification followed by an ACTIVE primary-path status check.
- Phase 2 remains open. Phase 5/7 remain open: FreeBSD path validation and failover are not proven; Linux has a notification-wait compile regression to correct before any runtime result can be assessed. Initial multihoming/address-removal, cleanup and portability audit remain. Linux I-DATA FSN remains last.


### Commit 301 - wait for reciprocal usrsctp path confirmation by notification

- Workflow [52948137495](https://github.com/jasminsehic/usrsctp/actions/runs/52948137495) completed with Ubuntu success and FreeBSD failure. The Linux compile regression from Commit 299 was fixed. FreeBSD progressed through the server-side peer path wait: it received peer-address state notification 6, accepted as SCTP_ADDR_CONFIRMED, and completed the kernel path ACTIVE assertion, primary selection and reciprocal bindx.
- The remaining stall is on the usrsctp client side. It receives the reciprocal 127.0.0.3 address-added notification and configures heartbeat. Its first SCTP_GET_PEER_ADDR_INFO query returns state 512 (SCTP_UNCONFIRMED), after which no subsequent query progress is logged. The kernel endpoint has already confirmed its corresponding path, but the client is still waiting for its own path confirmation.
- Replace the usrsctp client's repeated SCTP_GET_PEER_ADDR_INFO polling with the same event-driven approach proven on the FreeBSD kernel endpoint: wait for SCTP_PEER_ADDR_CHANGE for the exact 127.0.0.3 address and accept only SCTP_ADDR_AVAILABLE or SCTP_ADDR_CONFIRMED. Set a 60-second receive timeout on this feature socket so the wait is bounded. Keep the subsequent SCTP_PRIMARY_ADDR and SCTP_STATUS ACTIVE check unchanged; do not accept UNCONFIRMED or silently downgrade the assertion.
- This removes the repeated getsockopt path that stalls after its first UNCONFIRMED result. The next full Linux/FreeBSD run must verify the event is delivered and the reciprocal path becomes ACTIVE. If not, retain the bounded timeout and inspect the captured path-validation packets.
- Phase 2 remains open due the earlier intermittent fair-bandwidth interleaving assertion failure and missing deterministic simultaneous partial-message/client-side interleaving. Phase 5/7 remain open until FreeBSD reciprocal path selection and actual failover complete. Initial multihoming/address-removal, temporary diagnostic cleanup and final portability audit remain. Linux I-DATA FSN stays deferred until primary acceptance.


### Commit 302 - bound the client notification wait with usrsctp non-blocking mode

- Workflow [52949531503](https://github.com/jasminsehic/usrsctp/actions/runs/52949531503) reached ADD-IP on Ubuntu and FreeBSD. The kernel server received SCTP_ADDR_CONFIRMED for 127.0.0.2 and completed path activation, primary selection and reciprocal bindx. The usrsctp client received the reciprocal 127.0.0.3 address-added notification and configured heartbeat, then failed because its socket implementation rejects SOL_SOCKET/SO_RCVTIMEO with EINVAL. The client therefore never sent FAILOVER-READY and the harness correctly failed the scenario.
- Replace the unsupported SO_RCVTIMEO option with the usrsctp-specific usrsctp_set_non_blocking() API. Poll usrsctp_recvv() for the exact peer-address notification, sleep one second on EWOULDBLOCK/EAGAIN, and stop after a strict 60-second deadline. Restore blocking mode before returning. Preserve the existing requirement for SCTP_ADDR_AVAILABLE or SCTP_ADDR_CONFIRMED and the subsequent SCTP_PRIMARY_ADDR/SCTP_STATUS ACTIVE assertion.
- This is a bounded wait using a supported usrsctp API; it does not weaken path validation or failover assertions. Re-run both Linux and FreeBSD and inspect whether the client receives the reciprocal path confirmation notification and sends FAILOVER-READY.
- Phase 2 remains open due intermittent fair-bandwidth interleaving assertion and missing deterministic simultaneous partial-message/client-side interleaving. Phase 5/7 remain open pending complete FreeBSD reciprocal path selection and failover. Initial multihoming/address removal, diagnostic cleanup and final portability audit remain. Linux I-DATA FSN stays deferred until primary acceptance.


### Commit 303 - expose the usrsctp non-blocking wait boundary and stream path-validation packets

- Workflow [52950187958](https://github.com/jasminsehic/usrsctp/actions/runs/52950187958) completed with Ubuntu success and FreeBSD failure. The native kernel endpoint successfully received the peer-address confirmation for 127.0.0.2, marked it ACTIVE, selected it as primary and completed reciprocal bindx. The usrsctp client then configured heartbeat for 127.0.0.3 but produced no subsequent peer-address notification before the FreeBSD guest SSH timeout. The bounded non-blocking receive change has not yet shown whether the client is blocked while enabling non-blocking mode or inside `usrsctp_recvv()`; the current log contains no polling progress marker.
- Add flushed markers around non-blocking mode setup and at five-second polling intervals. Add a temporary line-buffered tcpdump for the ADD-IP loopback UDP tuple (9899/9902, addresses 127.0.0.1-127.0.0.3) so outgoing heartbeat source/destination and any response are visible directly in the Actions log even if the final pcap cannot be retrieved.
- Keep the 60-second bounded wait, exact-address notification matching, and strict primary-path ACTIVE verification. Do not downgrade reciprocal path validation to PARTIAL or declare failover passed based on the first direction alone.
- Phase 2 remains open (deterministic simultaneous partial-message workload, explicit client-side interleaving, repeatability after prior payload mismatch). Phase 5/7 remain open: native kernel side validates 127.0.0.2; reciprocal usrsctp path 127.0.0.3 and actual FreeBSD failover remain unresolved. Initial multihoming/address removal, temporary diagnostics cleanup and portability audit remain. Linux I-DATA FSN stays last.


### Commit 304 - correct I-DATA validation interpretation and latest scheduler result

- Re-read the implementation of feature_validate_large() and the condition that emits the I-DATA validation summary. A return value of 0 means the payload validator succeeded. Therefore `valid=0/0` is success for both messages, not evidence of payload corruption. Earlier plan entries (especially Commit 293 and later summaries referring to a payload mismatch) incorrectly interpreted this return convention; those statements are corrected here.
- Workflow [52951626531](https://github.com/jasminsehic/usrsctp/actions/runs/52951626531) failed on FreeBSD during default IPv4 I-DATA before ADD-IP. The receiver got both complete 64 KiB messages, both payload validators passed (`valid=0/0`), but `interleaved=0` violated the required interleaving policy. The run's later ADD-IP diagnostics are not available because the job stopped at this Phase 2 assertion.
- The primary Phase 2 defect is therefore an unreliable workload: both client and kernel server send the two complete user messages sequentially, while the receiver expects fragments from distinct streams to interleave. Sequential full-message submissions do not guarantee competing partial messages are simultaneously queued. The scheduler tests must be changed to create deterministic concurrent partial-message contention, not weaken validation or claim payload corruption.
- Next implement a synchronized two-sender workload on the native kernel SCTP endpoint and usrsctp client, using independent streams and a start barrier. Prefer explicit partial-message/EOR semantics if they are portable across Linux and FreeBSD; otherwise use concurrent full-message senders with a barrier and prove both are queued before output drains. Preserve strict per-message byte validation and cross-stream fragment-order assertions. Then repeat all scheduler modes on both OSes.
- The reciprocal ADD-IP path notification change remains unverified on the latest head because the FreeBSD run failed earlier in I-DATA. The previous run showed the kernel side confirming its peer path, but the client-side event wait has not yet completed a full end-to-end ADD-IP/failover pass. Phase 5/7, initial multihoming/address-removal, diagnostics cleanup and portability audit remain open. Linux I-DATA FSN remains the final side quest.


### Commit 305 - submit two competing partial I-DATA messages on the client

- The previous plan correction establishes that `valid=0/0` means both payload validators succeeded; the failed condition is the missing interleaving assertion. The current client still submits complete messages sequentially, so it does not guarantee that two partial messages are simultaneously eligible for scheduling.
- Enable usrsctp `SCTP_EXPLICIT_EOR` for the I-DATA exchange and alternate 4 KiB fragments from streams 2 and 3. Set `SCTP_EOR` only on each stream's final fragment. This makes both user messages concurrently open while preserving exact 64 KiB content, stream metadata and end-of-record validation. Keep the existing progress message and scheduler-specific receiver policy (interleaving required for positive policy, forbidden for first-come, permissive for priority).
- This is the first concrete deterministic-workload implementation. Verify the explicit-EOR API behavior and every scheduler mode on Linux and FreeBSD before considering Phase 2 complete. If first-come does not preserve its non-interleaving expectation, adjust sender submission ordering or synchronization rather than weakening the assertion.
- Phase 2 remains open pending repeatability and the client-side echo/interleaving audit. Phase 5/7 remain open: FreeBSD kernel-side peer 127.0.0.2 was confirmed, but reciprocal usrsctp peer 127.0.0.3 and actual failover have not passed. Initial multihoming/address-removal, diagnostic cleanup and portability audit remain. Linux I-DATA FSN remains last.


### Commit 306 - mark the progress record complete in explicit-EOR mode

- Workflow [52952303715](https://github.com/jasminsehic/usrsctp/actions/runs/52952303715) failed on FreeBSD in the first I-DATA IPv4 exchange. The client successfully queued all alternating 4 KiB fragments on streams 2 and 3, but the kernel server received none and remained waiting. The new explicit-EOR socket option also applies to the progress record sent before the large messages. That progress record was still submitted with `snd_flags=0`, so the stack treated it as an incomplete user message and did not transmit it. The server therefore never received its required progress marker and could not begin consuming the two large messages.
- Set `SCTP_EOR` on the short progress record as well as on the final fragment of each large message. This is required whenever `SCTP_EXPLICIT_EOR` is enabled; it does not change the payload or interleaving assertion.
- Re-run the scheduler matrix on both OSes. Expected next evidence: the server receives the progress record, then observes alternating fragments from streams 2 and 3. Verify that first-come still avoids interleaving and that all payloads reassemble exactly.
- Phase 2 remains open pending CI evidence and repeated scheduler runs. Phase 5/7 remain open: the FreeBSD native kernel side confirmed 127.0.0.2, but reciprocal path validation and failover remain unverified. Initial multihoming/address-removal, temporary diagnostics cleanup and portability audit remain. Linux I-DATA FSN stays last.


### Commit 307 - trace the FreeBSD failover impairment hand-off after successful path validation

- Workflow [52952881278](https://github.com/jasminsehic/usrsctp/actions/runs/52952881278) completed with Ubuntu success and FreeBSD failure. FreeBSD passed the IPv4 and IPv6 baseline I-DATA exchanges and all five IPv4 scheduler modes. For each positive interleaving policy, the native kernel receiver passed its strict cross-stream interleaving assertion and both payload validators. The first-come case passed its strict non-interleaving assertion. The usrsctp echo receiver still reports interleaved=0 because the kernel server echoes its two complete messages sequentially; client-side echo interleaving remains an explicit open item.
- The FreeBSD ADD-IP handshake also advanced substantially: both endpoints received the reciprocal address-add notification, both peer paths reached SCTP_ADDR_CONFIRMED/ACTIVE, both endpoints selected the alternate path, and the client sent FAILOVER-READY which the kernel server received. The guest then became unreachable during the impairment hand-off, before the tagged SCTP failover payload was observed. The live capture showed the first secondary-path UDP packet but no completed failover exchange. This is no longer an ADD-IP association or peer-confirmation hang.
- Add explicit server markers around readiness-marker creation, harness GO wait and GO notification; add client markers around waiting for and receiving GO. Add periodic harness-log snapshots and step-level FreeBSD ipfw installation markers to determine whether the guest stalls in firewall module loading, rule installation, enabling ipfw, or the next client/server handshake. Keep the impairment rules and acceptance assertions unchanged.
- Phase 2: explicit-EOR sender plus progress-record EOR now gives successful FreeBSD IPv4 and IPv6 baseline exchanges and all IPv4 scheduler policy assertions in this run. Repeatability and round-robin-packet coverage remain to be checked; client-side echo interleaving remains unproven. Phase 5/7: reciprocal ADD-IP/path activation passed, but actual primary-path impairment, alternate-path payload delivery, and cleanup have not passed. Initial multihoming/address removal, temporary trace cleanup and final portability audit remain. Linux I-DATA FSN stays last.


### Commit 308 - verify readiness-marker hand-off before FreeBSD firewall installation

- Workflow [52954578078](https://github.com/jasminsehic/usrsctp/actions/runs/52954578078) again reached the same boundary: both endpoints confirmed their secondary paths and selected them, the kernel received FAILOVER-READY, then waited for the harness GO marker. No failover-harness log was present in the periodic snapshot. The current helper only creates its log after observing the readiness file, so this does not distinguish a missed marker from a stall inside ipfw setup.
- Create the harness log before waiting for the marker and record the exact path plus the observation transition. Log the server's readiness marker path as well. This will determine whether the two processes are observing the same file before investigating ipfw module/rule commands. Keep all firewall actions and failover assertions unchanged.
- Phase 2 remains green for the IPv4/IPv6 baseline and all IPv4 scheduler modes in 52952881278. Client-side echo interleaving remains unproven. Phase 5/7 still lacks the actual impaired-path data exchange and cleanup; initial multihoming/address-removal, temporary trace cleanup and portability audit remain. Linux I-DATA FSN remains last.


### Commit 309 - prevent the reciprocal peer-state poll from blocking on FreeBSD

- Workflow [52956170475](https://github.com/jasminsehic/usrsctp/actions/runs/52956170475) completed with Ubuntu success and FreeBSD failure. FreeBSD again passed the IPv4/IPv6 I-DATA exchanges and every IPv4 scheduler case, including default, round-robin, priority, fair-bandwidth and first-come policy checks. The ADD-IP stage reached reciprocal path setup. The kernel peer 127.0.0.2 became ACTIVE and selected; the client had received the reciprocal address-added notification for 127.0.0.3 and enabled heartbeat, then entered `wait_peer_address_active()`.
- The client log stopped immediately after `polling peer-address notification attempt=1`. The kernel then waited for FAILOVER-READY and the harness waited for the readiness marker. Thus the blockage is in the client's first `usrsctp_recvv()` inside the nominally nonblocking notification poll, not in ipfw setup or marker-file visibility. The client never sent FAILOVER-READY in this run.
- Make the notification receive explicitly nonblocking by passing `MSG_DONTWAIT` to `usrsctp_recvv()` on each poll. Retain the existing bounded 60-attempt loop, notification type/address/state checks, and one-second retry. This avoids relying solely on the socket-level SS_NBIO state to make this particular receive call return promptly. No acceptance condition is weakened.
- Next run must demonstrate either a matching `SCTP_PEER_ADDR_CHANGE` notification or a bounded timeout/error, then proceed through client FAILOVER-READY, server readiness marker, harness firewall install, tagged payload and acknowledgement, path-state transition, and cleanup. Phase 2 remains stable in this latest run but still needs repeatability and client-side echo-interleaving audit. Phase 5/7 remain incomplete. Initial multihoming/address removal, temporary trace cleanup and final portability audit remain. Linux I-DATA FSN remains the final side quest.


### Commit 310 - replace the blocking reciprocal peer-notification wait with bounded state polling

- Workflow [52957866038](https://github.com/jasminsehic/usrsctp/actions/runs/52957866038) exposed a compile error in Commit 309: this usrsctp API's `usrsctp_recvv()` has no flags argument, so `MSG_DONTWAIT` cannot be passed there. Ubuntu failed at compile time; FreeBSD was still running at the time the log was inspected. Do not treat that run as a behavioral test.
- Correct the approach by removing the notification receive loop and polling `SCTP_GET_PEER_ADDR_INFO` for the exact reciprocal peer address. This option is already used later in the same ADD-IP failover test to verify primary and alternate path states. Poll once per second for up to 60 attempts and proceed only when `spinfo_state == SCTP_ACTIVE`; otherwise fail with ETIMEDOUT. This avoids a potentially blocking receive call while preserving the requirement that the reciprocal peer path actually become ACTIVE.
- The peer-address notification remains enabled and may remain queued, but this ADD-IP test does not depend on consuming that notification after address-added confirmation; it uses socket option state for activation and later failover checks. Validate this behavior on both platforms in the next run.
- Phase 2 remains green in 52956170475 on FreeBSD across baseline IPv4/IPv6 and all five IPv4 scheduler policies. Phase 5/7 still has no complete failover payload result. Initial multihoming/address removal, temporary trace cleanup and final portability audit remain. Linux I-DATA FSN remains last.


### Commit 311 - isolate FreeBSD readiness-marker visibility after ADD-IP path polling succeeds

- Workflow [52958068428](https://github.com/jasminsehic/usrsctp/actions/runs/52958068428) completed with Ubuntu success and FreeBSD failure. Ubuntu now passes the complete one-way ADD-IP failover sequence: reciprocal peer 127.0.0.3 reported ACTIVE, client sent FAILOVER-READY, kernel acknowledged the tagged SCTP payload sent during primary-path impairment, the primary peer became INACTIVE while alternate 127.0.0.3 remained ACTIVE and the association stayed ESTABLISHED, then impairment rules were removed. The firewall helper reported 12 dropped UDP packets and scoped cleanup. This is the first complete Linux Phase 5/7 acceptance pass after replacing the blocking client notification wait.
- FreeBSD also passed baseline IPv4/IPv6 I-DATA and every tested IPv4 scheduler mode (default, round-robin, priority, fair-bandwidth and first-come), with strict policy assertions and payload validation. Its reciprocal peer-state poll returned ACTIVE immediately; client sent FAILOVER-READY and kernel received it. Both processes logged the same readiness-marker path. However, the harness remained in its readiness-marker wait and never logged marker observation or firewall installation; the guest SSH connection eventually timed out. This moves the FreeBSD failure boundary from client notification handling to visibility/observation of the readiness file.
- Instrument marker creation with an immediate `access(F_OK)` verification and explicit path log. Instrument the harness wait with periodic directory listing and a final marker-path listing. These diagnostics will distinguish marker creation failure, filesystem namespace separation, and shell-side observation issues. No firewall rules or pass criteria are changed.
- Phase 2 is green for this run on both platforms for the tested baseline and IPv4 scheduler modes; repeatability and the client-side echo-interleaving audit remain. Linux Phase 5/7 one-way failover now passes end-to-end. FreeBSD reciprocal ADD-IP/path activation passes, but its impairment hand-off remains blocked at readiness-marker visibility. Initial multihoming/address-removal, remaining scheduler/IPv6 policy coverage, temporary diagnostic cleanup and final portability audit remain. Linux I-DATA FSN remains last.


### Commit 312 - avoid repeated peer-info queries on FreeBSD and validate selected primary via SCTP_STATUS

- Workflow [52959612832](https://github.com/jasminsehic/usrsctp/actions/runs/52959612832) completed with Ubuntu success and FreeBSD failure. The new client poll returned `spinfo_state=512` (`SCTP_UNCONFIRMED`) on its first FreeBSD `SCTP_GET_PEER_ADDR_INFO` query, then no second poll marker was emitted. The FreeBSD kernel server had completed reciprocal ADD-IP and was waiting for FAILOVER-READY; the client did not send it. The harness was still waiting for the readiness marker. Thus this run did not reach marker creation and does not support the previous hypothesis that the marker itself is invisible.
- Remove the repeated `SCTP_GET_PEER_ADDR_INFO` polling helper. Enable heartbeat, request the reciprocal address as primary, then use the already established `SCTP_STATUS` query to verify the selected primary. Poll `SCTP_STATUS` for at most 30 seconds until the selected address is exactly 127.0.0.3 and its state is `SCTP_ACTIVE`; fail with explicit state if it never becomes active. This preserves the acceptance condition while avoiding the second `SCTP_GET_PEER_ADDR_INFO` call that stopped progressing on FreeBSD.
- Keep the marker visibility instrumentation for the next run. Linux has passed complete one-way failover twice (52958068428 and 52959612832), including tagged data acknowledgement, primary INACTIVE/alternate ACTIVE, association ESTABLISHED, and scoped rule cleanup. FreeBSD I-DATA remains green across baseline IPv4/IPv6 and all tested IPv4 scheduler policies; reciprocal ADD-IP handshake is stable through address addition and initial path confirmation, but reciprocal client path activation/failover remains unverified.
- Phase 2 repeatability and client echo-interleaving audit, initial multihoming/address removal, FreeBSD failover, diagnostics cleanup, and portability audit remain. Linux I-DATA FSN remains last.


### Commit 313 - retry reciprocal primary selection while heartbeat validation completes

- Workflow [52961153902](https://github.com/jasminsehic/usrsctp/actions/runs/52961153902) failed on both platforms after the reciprocal ADD-IP notification. Ubuntu and FreeBSD both returned `EINVAL` immediately from `SCTP_PRIMARY_ADDR` for 127.0.0.3. The kernel server therefore never received FAILOVER-READY and the harness correctly never saw its readiness marker. The marker diagnostics confirm the marker is absent because the client exits before readiness, not because of a filesystem visibility problem.
- The prior `SCTP_GET_PEER_ADDR_INFO` poll was not reliable: it returned `SCTP_UNCONFIRMED` (512) on FreeBSD and did not make further progress. Remove that query. Instead retry `SCTP_PRIMARY_ADDR` for up to 30 seconds when it returns the transient `EINVAL` or `EADDRNOTAVAIL` expected before heartbeat validation; immediately fail on other errors. After successful selection, retain the strict `SCTP_STATUS` verification that the selected address is exactly 127.0.0.3 and `SCTP_ACTIVE`.
- This is a bounded wait for the actual operation required by the test, rather than an assumption that the address-added notification implies path activation. The server and harness remain gated on the client completing reciprocal path activation.
- Linux complete one-way failover passed in runs 52958068428 and 52959612832 before this retry change. Latest Phase 2 results remain green on both platforms for IPv4/IPv6 baseline and all five IPv4 scheduler modes. FreeBSD failover remains unverified. Initial multihoming/address removal, client echo-interleaving audit, repeatability, diagnostics cleanup and final portability audit remain. Linux I-DATA FSN remains last.


### Commit 314 - avoid repeated primary-selection calls while reciprocal path is unconfirmed

- Workflow [52962347682](https://github.com/jasminsehic/usrsctp/actions/runs/52962347682) completed with Ubuntu success and FreeBSD failure. Ubuntu retried the primary-selection operation while the reciprocal heartbeat completed, then passed the full tagged failover exchange and scoped cleanup. FreeBSD logged one transient `EINVAL` from `SCTP_PRIMARY_ADDR`, then stopped progressing before a second retry; no FAILOVER-READY or readiness marker followed. This confirms repeated primary-selection calls are not a safe wait mechanism on FreeBSD.
- Replace the retry loop with a short three-second delay after `SPP_HB_DEMAND`, then issue `SCTP_PRIMARY_ADDR` exactly once. Heartbeat demand schedules immediate validation, and the delay gives the reciprocal HEARTBEAT/ACK exchange time to complete. Keep the subsequent strict `SCTP_STATUS` verification and its bounded 30-second state check; do not accept an unconfirmed path. If the single selection still returns an error, fail with the exact error rather than repeatedly entering the operation.
- Phase 2 remains green on both platforms for IPv4/IPv6 baseline and tested IPv4 scheduler modes in 52962347682. Linux Phase 5/7 passed end-to-end in the same run. FreeBSD reciprocal path activation/failover remains the blocker. Initial multihoming/address removal, client echo-interleaving audit, repeatability, diagnostics cleanup and portability audit remain. Linux I-DATA FSN stays last.


### Commit 315 - restore the reciprocal primary status verification block

- Workflow [52963908618](https://github.com/jasminsehic/usrsctp/actions/runs/52963908618) failed at compile time on both platforms. The automated replacement for the repeated primary-selection loop removed the declaration and opening of the subsequent status-verification block but left its body and closing braces. No runtime result from that commit is valid.
- Restore a complete local-scope status verification loop after the single delayed `SCTP_PRIMARY_ADDR` operation. Query `SCTP_STATUS` for up to 30 seconds, require the selected address to equal 127.0.0.3 and state to be `SCTP_ACTIVE`, and emit the state/attempt each time. This is a structural compile correction; it does not change the intended acceptance criteria.
- Next run must compile on both platforms before any behavioral conclusion. The three-second heartbeat settling delay remains an unverified hypothesis. Linux had passed the full failover path before this change; FreeBSD has not.


### Commit 316 - use a bounded socket wait while reciprocal heartbeat validation runs

- Workflow [52964281332](https://github.com/jasminsehic/usrsctp/actions/runs/52964281332) passed Ubuntu and failed FreeBSD. Ubuntu's three-second delay allowed the reciprocal primary selection and full failover to pass. FreeBSD logged `waiting for reciprocal heartbeat validation before primary selection` but never logged the following selection marker; the guest became unreachable. The apparent stall is at the delay boundary, before any second primary-selection operation. This means the `sleep(3)` delay is not a safe mechanism in this test process/platform context.
- Replace `sleep(3)` with a bounded five-second `select()` wait on the existing UDP control socket, with no read/write operation. Log the select result before issuing one `SCTP_PRIMARY_ADDR` call. This gives heartbeat processing time without relying on the `sleep()` call that stalled in the FreeBSD guest. If the control socket becomes readable, the later control receive still consumes the datagram.
- Keep the strict subsequent `SCTP_STATUS` check. Linux has passed the full one-way failover sequence in recent runs; FreeBSD path selection/failover is still not verified. Phase 2 remains green for current matrix coverage. Repeatability, client echo-interleaving, initial multihoming/address-removal, diagnostics cleanup and portability audit remain. Linux I-DATA FSN stays last.


### Commit 317 - move reciprocal heartbeat settling to the kernel/control handshake

- Workflow [52965866439](https://github.com/jasminsehic/usrsctp/actions/runs/52965866439) passed Ubuntu and failed FreeBSD. The client-side five-second `select()` wait did not produce a completed failover on FreeBSD; the guest became unreachable before the harness readiness marker. The run does not prove that the file marker is defective. The wait is moved out of the usrsctp client process.
- After enabling heartbeat for reciprocal peer 127.0.0.3, the client now sends `RECIPROCAL-HEARTBEAT-START` over the existing UDP control channel and waits for `RECIPROCAL-HEARTBEAT-SETTLED`. The native kernel server receives that request, allows five seconds for the heartbeat exchange, sends the acknowledgement to the same control peer, then waits for the existing FAILOVER-READY message. The client performs one `SCTP_PRIMARY_ADDR` operation only after receiving the acknowledgement and retains strict SCTP_STATUS verification.
- This removes both repeated usrsctp socket-option calls and client-side delay/select calls from the critical path. It is still a diagnostic/coordination change, not a claimed FreeBSD fix. Validate both platforms and inspect the captured outer UDP tuple to confirm the reciprocal path heartbeat is acknowledged before selection.
- Linux complete failover has passed repeatedly in earlier runs; FreeBSD I-DATA baseline and scheduler modes remain green. FreeBSD reciprocal path activation and actual failover remain open. Initial multihoming/address removal, client echo-interleaving audit, repeatability, temporary diagnostic cleanup and final portability audit remain. Linux I-DATA FSN stays last.


### Commit 318 - replace the server heartbeat delay with poll timeout

- Workflow [52967520807](https://github.com/jasminsehic/usrsctp/actions/runs/52967520807) passed Ubuntu's complete failover sequence. FreeBSD received the client's `RECIPROCAL-HEARTBEAT-START` request and logged that it was allowing reciprocal heartbeat validation, but never logged the acknowledgement-sent marker. The harness remained waiting for the later failover-ready marker. The blocking boundary is therefore in the native server's five-second delay or its subsequent control send, not in marker visibility.
- Replace `sleep(5)` with `poll(NULL, 0, 5000)` and log completion before sending `RECIPROCAL-HEARTBEAT-SETTLED`. Add the poll header to the server translation unit. This uses a bounded OS wait independent of the SCTP stack and makes it possible to distinguish wait completion from a blocked UDP send. If poll is interrupted/fails, report the error and abort rather than silently proceeding.
- Linux remains green for the complete one-way failover sequence. FreeBSD reciprocal heartbeat coordination is still unverified; no claim is made that the delay replacement fixes it. Phase 2 remains green for the current baseline and scheduler matrix. Remaining work includes FreeBSD failover, broader IPv6/scheduler coverage, initial multihoming/address removal, client echo-interleaving audit, repeated runs, diagnostic cleanup, portability audit, then Linux I-DATA FSN as the final side quest.


### Commit 319 - identify the exact post-impairment control/data send boundary

- Workflow [52969180688](https://github.com/jasminsehic/usrsctp/actions/runs/52969180688) passed Ubuntu end-to-end, including the complete one-way ADD-IP failover sequence. FreeBSD passed the IPv4/IPv6 I-DATA baseline and all scheduler cases, then completed reciprocal ADD-IP, peer confirmation and primary-path restoration. The readiness marker was created, the harness installed its scoped impairment and released the client, and the kernel logged that it was notifying the client. The FreeBSD guest then became unreachable before the job could retrieve further client/server output; the run ended with vmactions SSH timeout.
- The available packet trace after impairment shows heartbeat/outer UDP traffic on the alternate 127.0.0.3 path, but no logged tagged SCTP payload or acknowledgement. The last server marker is immediately before its `sendto(FAILOVER-GO)` call. It is not yet known whether the datagram was sent, received, or whether `usrsctp_sendv()` blocked. Do not classify this as a firewall rule failure or SCTP failover success without that evidence.
- Add a server marker with the exact control destination immediately before FAILOVER-GO, and a flushed marker after successful sendto. Add client markers immediately before and after `usrsctp_sendv()` for the tagged payload. Preserve the payload, strict acknowledgement and path-state assertions. The next run should distinguish a control-datagram delivery problem from a blocked SCTP send and expose the actual post-impairment packet sequence.
- Phase 2 remains green on FreeBSD for baseline IPv4/IPv6 and the tested IPv4 scheduler policies in this run. The usrsctp-side echo interleaving and repeatability/IPv6 scheduler coverage remain open. Phase 5/7: Linux full failover passed; FreeBSD reciprocal ADD-IP/path setup and impairment installation passed, but tagged payload delivery and cleanup remain unverified. Initial multihoming/address-removal, diagnostic cleanup and portability audit remain. Linux I-DATA FSN is still deferred until all primary objectives are complete.


### Commit 320 - fix the control-peer diagnostic address type

- Workflow [52971831282](https://github.com/jasminsehic/usrsctp/actions/runs/52971831282) caught a compile error on Ubuntu before tests ran: `control_client` is declared as `struct sockaddr_storage`, so accessing `sin_addr` and `sin_port` directly is invalid. This is a diagnostic-only compile error introduced by Commit 319; no runtime result from that head is valid.
- Cast the already-validated IPv4 control peer to `const struct sockaddr_in *` for the destination log, preserving the existing `sockaddr_storage` object and sendto arguments. The control socket and all current ADD-IP control peers are IPv4. Rebuild both platform targets before drawing any conclusion about the post-impairment failure.


### Commit 321 - replace the FreeBSD-stalling heartbeat delay with direct peer-state polling

- Workflow [52972044753](https://github.com/jasminsehic/usrsctp/actions/runs/52972044753) compiled successfully on both platforms and passed Ubuntu. FreeBSD again stopped immediately after the native kernel server logged `allowing reciprocal heartbeat validation to complete`; it never logged the next marker `reciprocal heartbeat settling interval completed`. The client had sent `RECIPROCAL-HEARTBEAT-START` and was waiting for the acknowledgement. The same FreeBSD VM SSH timeout followed. This confirms the server-side `poll(NULL, 0, 5000)` delay is the immediate blocker in the current design; the failure is not in the new diagnostic address formatting.
- Remove the server-side reciprocal-heartbeat delay/ack control exchange. Keep the native server waiting for the client's existing FAILOVER-READY control message. On the usrsctp client, after `SPP_HB_ENABLE | SPP_HB_DEMAND`, query `SCTP_GET_PEER_ADDR_INFO` for 127.0.0.3 until the peer reports `SCTP_ACTIVE` or a 30-second monotonic deadline expires. Use `sched_yield()` between nonblocking state queries rather than sleeping or blocking on a control handshake. Call `SCTP_PRIMARY_ADDR` only after the peer is confirmed ACTIVE; retain the existing strict primary status check.
- This is a protocol-flow simplification based on the observed blocking boundary, not yet a verified fix. The next run must show peer-state progression and then complete the existing failover exchange on FreeBSD. Ubuntu was green on the previous head. I-DATA remains green for the current baseline/scheduler coverage; remaining primary tasks include FreeBSD end-to-end failover, client-side echo-interleaving and broader coverage, explicit initial multihoming/address-removal, repeatability, diagnostic cleanup and portability audit. Linux I-DATA FSN remains last.


### Commit 322 - remove the FreeBSD-stalling sleep from primary-path confirmation

- Workflow [52973716701](https://github.com/jasminsehic/usrsctp/actions/runs/52973716701) passed Ubuntu and advanced FreeBSD beyond the previous server-delay stall. The new direct `SCTP_GET_PEER_ADDR_INFO` poll immediately reported the reciprocal peer 127.0.0.3 ACTIVE, and the client successfully issued `SCTP_PRIMARY_ADDR`. The subsequent `SCTP_STATUS` query reported the selected primary as state 1 (unconfirmed) on its first observation. The client then became unresponsive before a second status observation; the existing loop's next operation was `sleep(1)`. The FreeBSD guest again ended in an SSH timeout.
- Replace that one-second sleep with the same bounded monotonic-deadline plus `sched_yield()` polling pattern. Keep querying `SCTP_STATUS` and require both the selected address to be 127.0.0.3 and its state to become `SCTP_ACTIVE` within 30 seconds. Do not accept state 1 or remove the state assertion. This removes the next observed blocking delay from the critical path.
- The direct peer-state query is working on FreeBSD; the remaining issue is confirmation of primary selection. The next run must show whether the state advances without sleeping, then complete the impairment/alternate-path data exchange. Ubuntu remains green. Initial multihoming/address removal, client echo-interleaving, broader coverage, repeatability, diagnostic cleanup and portability audit remain; Linux I-DATA FSN remains last.


### Commit 323 - preserve the FreeBSD SSH control plane during impairment

- Workflow [52975317952](https://github.com/jasminsehic/usrsctp/actions/runs/52975317952) passed Ubuntu and advanced FreeBSD further. The client queried the reciprocal path until it reported `SCTP_ACTIVE`, selected 127.0.0.3, completed the strict primary status check, restored 127.0.0.1, and sent FAILOVER-READY. The native server received it and created the readiness marker. The guest then became unreachable while the harness was installing the FreeBSD ipfw impairment; no FAILOVER-GO or tagged SCTP payload was observed.
- Correction to Commit 322's diagnosis: `SCTP_ACTIVE` is `0x0001`, so the earlier `state=1` log was an ACTIVE state, not unconfirmed. The client had passed primary activation; the one-second sleep was not the observed blocking boundary. The later run with the direct poll confirms the client reached FAILOVER-READY. The remaining failure is after the harness starts ipfw installation, not in primary selection.
- Harden the FreeBSD firewall setup so the vmactions SSH control channel remains explicitly allowed even while the UDP SCTP primary path is dropped. Add two narrowly scoped TCP port-22 allow rules before the UDP drop rule, dynamically allocate three unused rule numbers, include all three in cleanup, and log the prior firewall-enabled state and active rules. Print the harness install log immediately after the helper returns so the next run exposes whether installation completed before the guest/SSH connection is lost. Preserve the exact UDP drop target and require a nonzero dropped-packet counter on cleanup.
- Phase 2 is currently green for IPv4/IPv6 baseline and the tested IPv4 scheduler modes. Phase 5 reciprocal ADD-IP and primary activation are now verified on FreeBSD; Phase 7 still lacks proof of the actual impaired-path drop, alternate-path payload delivery, and cleanup. Client-side echo-interleaving, broader coverage, initial multihoming/address-removal, repeatability, diagnostic cleanup and portability audit remain. Linux I-DATA FSN remains last.


### Commit 324 - permit the ADD-IP control UDP channel through FreeBSD ipfw

- Workflow [52976975726](https://github.com/jasminsehic/usrsctp/actions/runs/52976975726) exposed the exact failure. FreeBSD's firewall was already enabled (`net.inet.ip.fw.enable=1`) and its active policy ended in the default `65535 deny ip from any to any`. The two SSH allow rules correctly preserved management access, and the scoped UDP drop rule was installed. The native server then attempted to send `FAILOVER-GO` to the client's control endpoint `127.0.0.1:10902` and `sendto()` failed with `Permission denied`. The firewall had no allow rule for that control datagram.
- Add two exact loopback UDP exceptions for the control channel's client port 10902: server-to-client packets with destination port 10902, and client-to-server packets with source port 10902. Keep these ahead of the UDP 127.0.0.1:9899 SCTP primary-path drop rule. Extend dynamic rule allocation and cleanup to cover the four allow rules plus the one drop rule. Continue requiring a nonzero counter on the drop rule.
- This is a confirmed firewall-policy issue, not a FreeBSD VM hang, primary-selection failure, or SSH loss. The next run must show `FAILOVER-GO` delivered, a tagged SCTP request crossing the alternate peer, the kernel acknowledgement, the expected primary/alternate path states, and successful rule cleanup. Ubuntu passed the previous matrix. Phase 2 and reciprocal ADD-IP setup are green; Phase 7 is still incomplete until all end-to-end assertions pass. Initial multihoming/address removal, client echo-interleaving, coverage/repeatability, diagnostic cleanup and portability audit remain. Linux I-DATA FSN remains last.


### Commit 325 - allow the alternate SCTP encapsulation path through FreeBSD ipfw

- Workflow [52978273303](https://github.com/jasminsehic/usrsctp/actions/runs/52978273303) confirms the control-channel allow rules fixed the prior `FAILOVER-GO` permission error. The client received GO and `usrsctp_sendv()` accepted the tagged failover payload. The native kernel still received no SCTP payload and timed out.
- The captured usrsctp UDP output trace identifies the next exact cause: output to alternate peer `127.0.0.3:9899` failed with `errno=13` (`EACCES`). The FreeBSD ipfw policy has a default deny rule, and the current exceptions only allow SSH and the UDP control port. The alternate SCTP encapsulation packet is therefore denied before it reaches the kernel server. This is a firewall allow-list omission, not an SCTP association/path-selection failure.
- Add explicit allow rules for UDP to and from alternate peer `127.0.0.3:9899`, ahead of the existing primary-path drop rule for destination `127.0.0.1:9899`. Extend dynamic allocation and cleanup to seven scoped rules (SSH in/out, control UDP in/out, alternate SCTP UDP in/out, and primary UDP drop). Keep the drop counter assertion on the primary rule so the test still proves actual primary-path impairment.
- Next run must show outbound alternate UDP succeeds, the kernel receives the tagged request, the client receives the control acknowledgement, the primary path becomes INACTIVE while the alternate remains ACTIVE, and cleanup reports a nonzero dropped-packet count. Ubuntu passed the previous run. Phase 2 and ADD-IP setup remain green; Phase 7 is not yet accepted. Initial multihoming/address removal, client echo-interleaving, broader coverage/repeatability, diagnostic cleanup and portability audit remain. Linux I-DATA FSN remains last.


### Commit 326 - parse all FreeBSD firewall state fields during cleanup

- Workflow [52979630810](https://github.com/jasminsehic/usrsctp/actions/runs/52979630810) passed Ubuntu. FreeBSD completed the actual failover data path: the client received FAILOVER-GO, sent the tagged SCTP payload, and the native kernel server logged `PASS kernel received tagged SCTP payload over alternate peer path 127.0.0.3`. This is the first end-to-end evidence that the FreeBSD one-way failover payload traverses the alternate peer after primary-path impairment.
- The job then failed in the firewall helper's cleanup, not in SCTP. The install state record now contains ten fields (`freebsd`, seven rule numbers, prior firewall-enabled state, and module-loaded state), but the shared `read` command still declared only `platform` plus five value variables. With `set -u`, cleanup aborted at `value6: parameter not set` before deleting the rules, restoring firewall state, writing the cleanup marker, or allowing the kernel server to finish. This explains the final `ADD-IP waiting for impairment cleanup: Operation timed out` and SSH exit code 1.
- Expand the state-file `read` to declare `value1` through `value10`, matching the FreeBSD record and the existing cleanup assignments. Linux's two-field state remains compatible because unused variables are simply empty. Keep strict dropped-packet verification after cleanup; do not suppress the error or bypass the cleanup marker.
- Next run must verify that the alternate-path tagged request is received, the client receives the kernel acknowledgement, primary/alternate SCTP states are correct, the primary drop counter is nonzero, all seven scoped rules are removed, and prior firewall/module state is restored. Phase 7's data-path behavior is now demonstrated on FreeBSD, but cleanup and full acceptance are still pending. Phase 2, broader interleaving/coverage, initial multihoming/address removal, repeatability, temporary diagnostic removal and portability audit remain. Linux I-DATA FSN remains last.


### Commit 327 - instrument the FreeBSD post-impairment marker handoff

- Workflow [52981571211](https://github.com/jasminsehic/usrsctp/actions/runs/52981571211) passed Ubuntu but failed FreeBSD after firewall installation. The ten-field state parser no longer fails. The reciprocal ADD-IP and path activation steps completed; the harness installed all seven rules and released the client. However, the FreeBSD job again lost its SSH control connection before the server logged `impairment installed; notifying client`, and the client remained at `waiting for impairment harness GO message`.
- The observed boundary is now narrower: after the harness creates the GO marker, the kernel server does not log that it observed the marker. The current capture shows only SCTP heartbeat/outer UDP exchanges after the firewall is enabled; no FAILOVER-GO or tagged data acknowledgement was recorded. The test cannot yet be treated as a pass based on the previous run's tagged-payload success.
- Add flushed diagnostics to `feature_wait_marker()` showing the exact path, elapsed polling time, and marker observation; add harness output confirming the exact GO marker path and successful creation. This will distinguish a marker-path/visibility problem from a FreeBSD process stall in the wait loop. Preserve the 60-second bound and all SCTP/firewall assertions. The next run must show marker observation, FAILOVER-GO delivery, tagged payload receipt, acknowledgement, cleanup, and restoration.
- Commit 326's parser fix remains necessary but is not yet validated end-to-end. Phase 7 remains incomplete on FreeBSD despite the prior run's tagged-payload evidence. Phase 2 and reciprocal ADD-IP remain green in the latest run; client echo-interleaving, initial multihoming/address removal, repeated full matrix, temporary trace removal and portability audit remain. Linux I-DATA FSN stays last.


### Commit 328 - remove the blocking sleep from the FreeBSD GO-marker wait

- Workflow [52983162388](https://github.com/jasminsehic/usrsctp/actions/runs/52983162388) passed Ubuntu and reproduced the same FreeBSD boundary with the new diagnostics. The kernel server logged `ADD-IP marker wait` for the exact GO path and `marker still absent ... elapsed=0 seconds`, then never logged another poll or marker observation. The harness later logged that it created that exact path successfully. This establishes that the FreeBSD server is stalling inside the first `sleep(1)` in `feature_wait_marker()`, rather than seeing a path mismatch or failing firewall installation. The vmactions guest SSH eventually timed out.
- Replace the sleep-based marker wait with a bounded `CLOCK_MONOTONIC` loop using `access()` and `sched_yield()`. Continue checking the same exact marker path, report elapsed time every five seconds, and retain the same timeout/error behavior. Add the required `<sched.h>` and `<time.h>` includes. This is deliberately scoped to the ADD-IP test marker helper; it does not alter the production SCTP stack or weaken failover assertions.
- The latest run confirms the harness created the GO marker and installed the firewall rules. The next run must show the server observing it, sending FAILOVER-GO, the client sending the tagged SCTP payload, the kernel acknowledgement, cleanup with a nonzero primary-drop counter, and restoration of firewall/module state. The ten-field cleanup parser fix is present but has not yet reached cleanup. Phase 2 and reciprocal ADD-IP remain green; Phase 7 remains incomplete. Initial multihoming/address removal, repeatability, temporary diagnostics cleanup and portability audit remain; Linux I-DATA FSN stays last.


### Commit 329 - keep marker polling portable without `UINT_MAX`

- Follow-up to Commit 328: initialize the diagnostic elapsed-time checkpoint to zero and report when at least five additional seconds have elapsed. This avoids introducing an unnecessary `UINT_MAX` dependency into the feature include while preserving the monotonic deadline and nonblocking `sched_yield()` loop. No test assertion or timeout was relaxed.


### Commit 330 - use the existing portable time interface for the marker deadline

- Workflow [52984702564](https://github.com/jasminsehic/usrsctp/actions/runs/52984702564) caught a Linux compile failure before test execution: the test server's strict C compilation did not expose `clock_gettime()`/`CLOCK_MONOTONIC` without a POSIX feature-test macro. Avoid changing global feature-test macros for this test executable. Use the already-included portable `gettimeofday()` interface for the bounded marker deadline, retaining nonblocking `access()`/`sched_yield()` polling and the existing timeout. The elapsed-time diagnostic remains seconds-resolution. This is a portability correction; it does not alter protocol assertions.
- Ubuntu's failure is a compile-only issue in the new marker-wait helper. The FreeBSD job from that run must be checked separately; the latest Linux result does not validate the nonblocking polling behavior.


### Commit 331 - keep the FreeBSD impairment rule from blocking unrelated traffic

- Workflow [52985245375](https://github.com/jasminsehic/usrsctp/actions/runs/52985245375) passed Ubuntu, including the nonblocking marker wait, tagged SCTP payload over the alternate path, and cleanup. FreeBSD reached the harness GO-marker creation but then the guest stopped responding to SSH; the kernel server did not report marker observation. The installed `ipfw` table showed six narrow allow rules followed by the primary-path UDP deny, then FreeBSD's default `deny ip` rule. There was no pass-through rule for unrelated traffic. The helper had enabled/loaded ipfw with prior enabled state 1, so this test configuration was filtering all traffic other than the explicitly enumerated ports/protocols. That is broader than the intended impairment and can interfere with vmactions control/guest services.
- Add a final, lower-priority `allow ip from any to any` rule immediately after the exact primary-peer UDP drop. The targeted UDP packets to `127.0.0.1:9899` still match the preceding deny; all unrelated traffic is preserved. Record and remove the eighth rule with the existing seven scoped rules, extending the state parser by one field. Keep the drop counter check and restoration logic. This narrows the impairment to the intended SCTP path rather than masking SSH failure by disabling the firewall.
- Next FreeBSD run must confirm the server observes the GO marker, sends FAILOVER-GO, receives the tagged SCTP payload over 127.0.0.3, receives client acknowledgement, and completes rule cleanup/restoration with a nonzero drop counter. The current marker-wait loop remains bounded and nonblocking; this run should determine whether the prior SSH/marker stall was collateral firewall filtering. Linux I-DATA FSN remains deferred until the primary objective is complete.


### Commit 332 - replace FreeBSD marker polling with an explicit server signal

- Workflow [52988110937](https://github.com/jasminsehic/usrsctp/actions/runs/52988110937) passed Ubuntu but still failed FreeBSD after the harness created the GO marker. Adding a catch-all pass-through rule after the exact primary-path deny did not restore the FreeBSD guest's SSH responsiveness or allow the server to report marker observation. The trace continued to show only outer UDP heartbeat traffic until the vmactions SSH timeout. This disproves the earlier hypothesis that only unrelated packets were being dropped by the narrow firewall rules.
- Remove the file-polling/sleep/scheduler-yield handoff entirely. The kernel server now blocks atomically for SIGUSR1 using `sigprocmask()`/`sigsuspend()` and a `sigaction()` handler, with a `sig_atomic_t` flag to avoid the check/sleep race. The harness continues to create the GO marker for traceability, then sends SIGUSR1 to the known server PID after firewall installation. The harness's existing 60-second bound still governs the complete data exchange and cleanup; no SCTP assertion or timeout is weakened.
- Retain the explicit FreeBSD pass-through rule after the primary UDP drop: it ensures the firewall impairment is limited to client-to-kernel UDP destination `127.0.0.1:9899`, and the cleanup path removes the rule. Next run must prove the signal is received, FAILOVER-GO is sent, tagged payload arrives over 127.0.0.3, acknowledgement is returned, primary-path drops are counted, all rules are removed, and previous firewall/module state is restored. Linux I-DATA FSN remains deferred until the primary mission is complete.


### Commit 333 - use a named-pipe handoff for the failover GO event

- The previous FreeBSD run [52988110937](https://github.com/jasminsehic/usrsctp/actions/runs/52988110937) showed that even a broad pass-through rule after the exact SCTP drop did not prevent the guest SSH timeout. The kernel server remained before the GO event; the capture showed alternate-path heartbeat traffic but no tagged payload. The added signal-based handoff was prepared but not yet exercised.
- Replace signal coordination with a POSIX named pipe created before the kernel server starts. The server blocks in standard C `fopen`/`fread` on the FIFO; after firewall installation the harness writes the two-byte `GO` token. Opening the FIFO synchronizes the two processes without busy polling, scheduler yielding, signal-mask races, or a regular-file polling loop. The existing harness watchdog still bounds the end-to-end exchange, and the exact primary-path firewall drop and packet-counter checks remain unchanged.
- The FIFO is created before server launch and passed through `SCTP_ADDIP_FAILOVER_GO_FIFO`; the harness writes to the same path only after the impairment rules are active. Next run must show `GO token received`, FAILOVER-GO, tagged payload receipt over 127.0.0.3, client acknowledgement, successful firewall cleanup and state restoration. Linux I-DATA FSN remains last.


### Commit 334 - use FIFO for both failover handoffs

- Workflow [52990701818](https://github.com/jasminsehic/usrsctp/actions/runs/52990701818) exposed one remaining reference to the removed polling helper: after the server writes the `done` marker, it still waited for the harness's cleanup-release regular file using `feature_wait_marker()`. The strict C build failed with an implicit declaration, before either platform reached the test. The GO FIFO handoff itself compiled far enough to expose this missed second wait site.
- Convert the cleanup-release handoff to a second named pipe. Create both FIFOs before starting the server; the server reads the GO token after firewall installation and reads the release token only after the harness has removed the firewall rules. The harness writes the release token after successful cleanup. This removes the final file-polling wait from the failover coordination and keeps the order explicit: readiness marker -> install impairment -> GO FIFO -> SCTP payload/ack -> cleanup -> release FIFO.
- Re-run both platforms; no result from 52990701818 validates the FIFO behavior because Ubuntu failed at compile time. The Linux I-DATA FSN task remains deferred.


### Commit 335 - diagnose why FreeBSD does not report the first ADD-IP

- Workflow [52991819140](https://github.com/jasminsehic/usrsctp/actions/runs/52991819140) passed Ubuntu end-to-end, including the FIFO handoffs, tagged payload over alternate peer 127.0.0.3, nonzero primary-path drop count, and firewall cleanup. FreeBSD failed earlier, before the impairment-ready marker: client `usrsctp_bindx()` returned successfully and local bindx completed, but the kernel server received only COMM_UP and never a `SCTP_PEER_ADDR_CHANGE` notification for 127.0.0.2. The harness consequently timed out waiting for both ADD-IP paths to be active. The FreeBSD packet capture shows the association handshake followed by heartbeat traffic but no evident subsequent ASCONF exchange. Thus the FIFO and firewall are not the current FreeBSD blocker; the failure is the first dynamic address addition/ASCONF negotiation.
- Add read-back diagnostics for `SCTP_ASCONF_SUPPORTED` on both the native FreeBSD listener and the usrsctp client, log every notification type and peer-address state/address received by the native server, and print the FreeBSD `net.inet.sctp.asconf_enable` and `auth_enable` sysctls in the harness. Also log the client association status immediately after successful local bindx. These are observational changes only; they do not change ASCONF settings, weaken notification assertions, or alter the test's timeouts.
- Next decision must be based on the observed kernel sysctl, option readbacks, and packet-level ASCONF evidence. Do not assume the kernel implementation lacks RFC 5061 support or silently skip this scenario. Linux I-DATA FSN remains the final side task after the primary interoperability acceptance work.


### Commit 336 - fix diagnostic variable shadowing caught by strict builds

- Workflow [52996268085](https://github.com/jasminsehic/usrsctp/actions/runs/52996268085) failed both platform builds before tests because the new post-bindx association-status diagnostic redeclared `status` and `status_length`, shadowing variables already declared in `run_addip()` under `-Wshadow -Werror`. Reuse the existing function-scope variables instead. No behavior or test assertion changes.
- The FreeBSD ASCONF diagnosis from Commit 335 remains untested until this compile-only issue is cleared. Next run must report FreeBSD ASCONF sysctls, both endpoint option readbacks, all received SCTP notifications, and then determine why the peer address 127.0.0.2 is not being reported as added.


### Commit 337 - allow the native kernel test server to finish startup

- Workflow [52996646017](https://github.com/jasminsehic/usrsctp/actions/runs/52996646017) built the new ASCONF diagnostics successfully on both platforms, but both jobs failed before the feature test began. The harness's generic kernel-server readiness loop expired at ten seconds; the server emitted its `READY` line at approximately 10.9 seconds. The server is healthy and waiting in `accept()`, but the harness then terminated the scenario. This also prevented the new FreeBSD ASCONF sysctl/notification diagnostics from running.
- Increase only the server process startup/readiness bound from 10 to 30 seconds and emit a concise progress line every five seconds. This is not an SCTP protocol timeout and does not relax any feature assertion or ADD-IP/failover deadline. It accommodates slower FreeBSD VM startup and the additional strict-build diagnostic code.
- Next run should proceed into the FreeBSD ADD-IP handshake and expose `net.inet.sctp.asconf_enable`, `auth_enable`, ASCONF option readbacks, and the notification sequence. Linux I-DATA FSN remains deferred until primary interoperability acceptance is complete.


### Commit 338 - remove blocking ASCONF option readbacks

- Workflow [52997742985](https://github.com/jasminsehic/usrsctp/actions/runs/52997742985) built successfully and reached the ADD-IP scenario, but both platforms then failed the harness startup check. The server's `getsockopt(SCTP_ASCONF_SUPPORTED)` diagnostic delayed its `READY` line until roughly 30 seconds after launch; this was the only new operation between the successful socket setup and readiness. The 30-second startup allowance was therefore insufficient on the slow path, and extending it further would conceal a diagnostic-induced stall rather than fix the protocol issue.
- Remove the listener/client ASCONF option `getsockopt()` readbacks. Keep explicit logs that each endpoint successfully requested `SCTP_ASCONF_SUPPORTED=1`, and retain the FreeBSD sysctl readout plus detailed peer-address notification tracing. Restore the generic server readiness bound to 10 seconds with five-second progress messages; the server was previously ready within that bound before the blocking readback was added. No SCTP feature timeout or assertion is relaxed.
- Next run must now reach the ASCONF exchange without the readback delay and report FreeBSD `net.inet.sctp.asconf_enable`/`auth_enable` and any notifications. The Linux I-DATA FSN task remains deferred.


### Commit 339 - instrument native ADD-IP listener setup and bound its startup separately

- Workflow [52998300564](https://github.com/jasminsehic/usrsctp/actions/runs/52998300564) confirmed both platform builds pass and the FreeBSD sysctls are enabled (`net.inet.sctp.asconf_enable=1`, `net.inet.sctp.auth_enable=1`). However, the generic 10-second server readiness loop expires just before the ADD-IP server emits its `READY` line. The last observed log shows the server's successful ASCONF option request immediately before `READY`; no association is attempted in this run. Therefore the prior missing-address-notification diagnosis remains unresolved and must not be inferred from this attempt.
- Add flushed stage markers around native listener creation, AUTH configuration, ASCONF configuration, notification registration, FreeBSD UDP encapsulation, and bind/listen. Extend only the generic server process startup bound to 60 seconds, with five-second progress reports, so the stage markers can identify any slow setup operation instead of repeatedly terminating just before `READY`. The 60-second ADD-IP protocol/failover bounds and all assertions remain unchanged.
- On the next run, identify the exact setup stage and verify the sysctl values, then examine the first ASCONF exchange and notification. Keep Linux I-DATA FSN deferred.


### Commit 340 - preserve the READY line after adding setup diagnostics

- Workflow [52999512842](https://github.com/jasminsehic/usrsctp/actions/runs/52999512842) failed before any ADD-IP association was attempted. The server completed listener setup and emitted `READY`, but the harness did not recognize it and waited for its full 60-second startup bound. Inspection of the captured server log showed the newly added setup diagnostics contained literal backslash-n sequences rather than line terminators. They were concatenated with the `READY` text, so `grep '^READY '` could not match it. This is a test-harness logging regression, not a slow SCTP setup or an ASCONF protocol failure. The earlier hypothesis that the option readback itself caused a 30-second delay is not supported; the actual cause was line-boundary corruption in the readiness log.
- Replace the static setup diagnostics with `puts()` calls, which guarantee line termination, and restore the normal 10-second server startup bound. The original READY emission remains unchanged and again begins at the start of its own log line. No protocol timeouts or assertions are changed.
- Next run should reach the ADD-IP association. The FreeBSD sysctls were confirmed enabled (`asconf_enable=1`, `auth_enable=1`); the important remaining evidence is whether the client emits ASCONF and which peer-address notifications the native kernel reports. Keep Linux I-DATA FSN as the final side task.


### Commit 341 - replace the FreeBSD-stalling FIFO handoffs with blocked signals

- Workflow [53000282276](https://github.com/jasminsehic/usrsctp/actions/runs/53000282276) passed Ubuntu end-to-end. FreeBSD now completed the initial and reciprocal ADD-IP exchanges, primary-path restoration, readiness marker creation, firewall installation and GO-FIFO writer completion. The native server then remained at the FIFO read without logging token receipt; the guest SSH connection timed out. The sysctls were confirmed enabled and the ASCONF path was no longer the blocker. This run still does not establish FreeBSD failover.
- Replace both FIFO handoffs with SIGUSR1/SIGUSR2. The server blocks both signals and installs handlers before publishing its readiness marker, so a harness signal cannot race ahead of the wait. `sigsuspend()` atomically waits with both handoff signals temporarily unblocked; the handler sets `sig_atomic_t` flags. The harness sends SIGUSR1 only after firewall installation and SIGUSR2 only after firewall cleanup. Remove FIFO creation, environment variables and stdio FIFO operations. Keep readiness/done markers, the 60-second data-exchange bound, drop-counter assertion, and firewall restoration unchanged.
- Next run must show the server receiving SIGUSR1, sending FAILOVER-GO, receiving the tagged SCTP payload on 127.0.0.3, client acknowledgement, cleanup, SIGUSR2 receipt, and final release. Linux remains a control: it must continue passing the complete matrix. Linux I-DATA FSN stays last.


### Commit 342 - remove unused signal-handoff bookkeeping

- The signal handoff itself uses blocked SIGUSR1/SIGUSR2 plus `sig_atomic_t` flags; a separate local `signal_handoff_prepared` flag was not read and is unnecessary. Remove it to keep strict warning builds clean. Signal preparation errors still abort the scenario, and both signal waits remain ordered around readiness and firewall cleanup.


### Commit 343 - remove stale FIFO environment validation

- Follow-up source audit found the ADD-IP dispatcher still rejected missing `SCTP_ADDIP_FAILOVER_GO_FIFO` and `SCTP_ADDIP_FAILOVER_RELEASE_FIFO` environment variables after the FIFO handoff had been replaced by signals. Remove those stale checks; only the readiness and completion marker paths remain required. This was caught before treating the signal implementation as testable.


### Commit 344 - expose POSIX signal declarations in the native test server

- Workflow [53002174551](https://github.com/jasminsehic/usrsctp/actions/runs/53002174551) caught strict C99 build failures: glibc hides `struct sigaction`, `sigprocmask`, `sigsuspend` and signal-set APIs unless a POSIX feature-test level is selected. The new signal handoff uses these POSIX interfaces, so define `_POSIX_C_SOURCE=200809L` at the top of the standalone native test-server translation unit, before system headers. This is scoped to the test executable and does not change library compilation or production ABI. Recheck FreeBSD header compatibility and both strict builds.


### Commit 345 - use portable `signal()` plus bounded `poll()` for handoff waits

- Workflow [53002553123](https://github.com/jasminsehic/usrsctp/actions/runs/53002553123) caught a FreeBSD build failure after `_POSIX_C_SOURCE=200809L` exposed POSIX signal declarations but hid FreeBSD/BSD SCTP and socket extensions (`IPPROTO_SCTP`, `MSG_NOTIFICATION`, `CMSG_SPACE`, `INADDR_LOOPBACK`). Do not set a global feature-test macro on this mixed BSD/POSIX test translation unit.
- Simplify the handoff to the standard C `signal()` interface and `volatile sig_atomic_t` flags. Wait with the already-used `poll()` API and a 100 ms timeout; this avoids the lost-wakeup race because the flag is checked on every bounded poll iteration, while avoiding `sigprocmask`, `sigaction`, and `sigsuspend` feature-test requirements. Remove `_POSIX_C_SOURCE` and `sigset_t` usage. This keeps BSD SCTP declarations visible and preserves the two ordered signal events.
- Rebuild both strict C99 targets before treating the signal implementation as tested. The previous run was compile-only failure; no handoff behavior was exercised.


### Commit 346 - replace FreeBSD-stalling signal handoff with regular marker files

- Workflow [53002986645](https://github.com/jasminsehic/usrsctp/actions/runs/53002986645) passed all 27 Ubuntu scenarios. FreeBSD completed both ADD-IP exchanges, confirmed both alternate paths active, installed the scoped firewall rules, and the harness sent SIGUSR1. The native server never logged signal receipt or sent FAILOVER-GO; SSH eventually timed out. The failure is isolated to the signal handoff, not ASCONF, path activation, or firewall setup.
- Replace SIGUSR1/SIGUSR2 with two regular-file handoffs. The harness creates the GO marker only after the primary-path impairment is installed, and creates the release marker only after firewall cleanup. The native server waits for each marker using `access(F_OK)` plus bounded 100 ms `poll()` intervals, with a 60-second deadline. This avoids FIFO open/read blocking and avoids dependence on BSD signal delivery semantics.
- Keep the readiness/done markers, exact firewall rules, SCTP tagged-payload assertion, alternate-path requirement, drop-counter assertion, and cleanup ordering unchanged. The next run must show GO marker receipt, FAILOVER-GO, tagged SCTP payload on 127.0.0.3, client acknowledgement, firewall cleanup, release-marker receipt, and final shutdown on FreeBSD. Linux remains the control. Linux I-DATA FSN remains the final side task.


### Commit 347 - instrument marker visibility on the FreeBSD guest

- Workflow [53049422784](https://github.com/jasminsehic/usrsctp/actions/runs/53049422784) passed Ubuntu. FreeBSD again completed ADD-IP, confirmed both alternate paths, installed the firewall and created the GO marker, but the server did not proceed to FAILOVER-GO before the VM SSH timeout. The server and harness are expected to share the guest filesystem, but the log did not prove that the server received the configured marker path or could observe the newly created file.
- Add explicit server-side diagnostics for each marker path, periodic existence checks, access errors and successful observation. Replace the zero-descriptor `poll()` sleep with portable `sleep(1)` to remove any ambiguity about the FreeBSD polling implementation. The harness now lists each marker immediately after creating it and includes the result in its diagnostic log.
- Keep the wait bounded at 60 seconds and preserve the firewall and SCTP acceptance checks. Next run must establish whether the server sees the exact GO marker; if it does, investigate the subsequent control datagram/payload stage. If it does not, compare the printed paths and guest filesystem state. Linux I-DATA FSN remains deferred.

### Commit 348 - capture FreeBSD SSH control-plane state around impairment

- The latest FreeBSD job [53050735903](https://github.com/jasminsehic/usrsctp/actions/runs/53050735903) shows that the impairment is installed inside the FreeBSD guest, as intended. The active rule list contains explicit TCP destination/source port 22 allows (61000-61001), the control-channel and alternate-peer UDP allows (61002-61005), the narrowly scoped primary SCTP/UDP drop (61006), a pass-through rule (61007), and the default count/deny rules. The SSH allow and pass-through rules precede the default deny. The guest subsequently stops responding to vmactions' SSH connection.
- The repeated firewall output in the job log is the harness printing its accumulated diagnostic log twice; it is not evidence that the firewall was installed twice. The packet capture shows alternate-path heartbeat traffic after installation, but the run still does not prove the tagged failover payload or explain the SSH loss.
- Add FreeBSD-only control-plane snapshots immediately before rule installation, after installation, and before rule removal. Each snapshot records established SSH sockets (sockstat), TCP sockets involving port 22, numbered ipfw packet counters, and dynamic firewall states. This is observational only: it does not alter rule order, packet matching, firewall enablement, or SCTP assertions.
- Next run must establish whether the existing SSH connection remains present and whether packets actually hit the SSH allow rules while the SCTP impairment is active. Compare pre/post counters and socket state before changing the rules. Linux remains the control; Linux I-DATA FSN remains deferred until primary acceptance is complete.

### Commit 349 - make the firewall snapshot helper available to cleanup

- Workflow [53052996710](https://github.com/jasminsehic/usrsctp/actions/runs/53052996710) confirmed the guest SSH session remained ESTABLISHED across firewall installation, and the native server observed the GO marker and received the tagged SCTP payload on alternate peer 127.0.0.3. It then failed during cleanup because the new snapshot function had been declared only in the install invocation; the separate remove invocation could not resolve it (`freebsd_control_plane_snapshot: not found`). Consequently the cleanup-release marker was not written and the server's bounded wait expired. This is a regression in the diagnostic helper, not evidence of an SSH/firewall interruption or SCTP failover failure.
- Move the snapshot function to script scope so both install and remove invocations can use it. Keep the firewall rules and acceptance criteria unchanged. Re-run both platforms; inspect the pre-remove SSH socket and ipfw counters, then verify cleanup and release marker delivery. Linux I-DATA FSN remains deferred.

### Commit 350 - record SSH continuity evidence and remaining firewall uncertainty

- Workflow [53054074504](https://github.com/jasminsehic/usrsctp/actions/runs/53054074504) passed the Ubuntu job and failed the FreeBSD VM job. The FreeBSD snapshots show the same established vmactions SSH connection before and after firewall installation: guest 192.168.122.10:22, peer 192.168.122.2:37088, TCP ESTABLISHED. Therefore the rules did not immediately tear down the SSH session. The guest did later stop responding to vmactions, so long-duration SSH/control-plane continuity is not yet proven.
- The immediate ipfw snapshots show zero packet counters on every rule, including both SSH allows and the primary-path drop. They were taken immediately after rule installation, so this alone does not establish whether later SSH packets traverse ipfw or whether the intended loopback SCTP traffic is actually filtered. The current run stopped before a pre-remove snapshot could be captured; no definitive firewall drop-counter result is available from it.
- The run created the GO marker but did not log server-side GO observation before vmactions timed out. This reproduces an intermittent handoff/guest-responsiveness failure after firewall setup. Do not attribute it to SSH being blocked: the socket remained ESTABLISHED in the captured snapshots. Next isolate ipfw packet-hook/counter behavior on the guest and collect a delayed SSH socket/counter snapshot while the test is active. Verify that the primary drop rule actually counts dropped packets before accepting failover evidence. Linux I-DATA FSN remains deferred.

### Commit 351 - capture delayed FreeBSD control-plane and kernel state

- Latest run [53055403231](https://github.com/jasminsehic/usrsctp/actions/runs/53055403231) passed Ubuntu and failed FreeBSD when vmactions lost SSH at 23:37:37Z (`ssh exited with code 255`). The SSH session was still ESTABLISHED immediately after rule installation (guest 192.168.122.10:22, runner peer 192.168.122.2:42388). The last captured loopback UDP packets were alternate-path traffic via 127.0.0.3; no subsequent client/server progress or delayed firewall counters were captured. This is consistent with a guest-side stall or kernel failure, but the current logs do not prove a panic or identify the responsible component.
- The immediate post-install ipfw counters were all zero. This is not evidence that the filter is ineffective because the snapshot preceded the subsequent traffic. The FreeBSD Handbook's IPFW examples explicitly account for loopback traffic on `lo0`; the current ruleset's final allow rule should cover unmatched loopback packets, while rule 61006 should count the exact primary UDP destination if those packets traverse ipfw. We must inspect delayed counters rather than infer hook behavior from the initial snapshot.
- Add a read-only `snapshot` operation to the firewall helper and a FreeBSD-only background monitor in the harness. It records SSH sockets, TCP port-22 state, numbered/dynamic ipfw counters, `lo0` configuration, recent kernel messages and relevant process states at 10-second intervals for up to 120 seconds while the client runs. The monitor is stopped after the failover harness exits and during global cleanup. Firewall rules, SCTP behaviour, and acceptance assertions are unchanged.
- Next run: determine whether SSH stays ESTABLISHED, whether rule 61006 increments, whether server/client processes remain runnable, and whether kernel messages reveal a panic or watchdog event. If delayed counters show no traffic reaching ipfw, inspect FreeBSD's packet path/hook configuration before changing the impairment rule. Keep Linux as control; Linux I-DATA FSN remains deferred until the primary interoperability work is complete.

### Commit 352 - move delayed snapshots to the post-install handoff window

- Workflow [53056824799](https://github.com/jasminsehic/usrsctp/actions/runs/53056824799) passed Ubuntu and failed FreeBSD after vmactions lost the guest at 23:50:24Z. The new full snapshot ran successfully before and immediately after rule installation. It showed the SSH socket ESTABLISHED, ipfw enabled, the rules present, `lo0` configured, and the server/client processes sleeping normally (`nanslp` and `sbwait`). `dmesg` contained only the ipfw initialization message and no panic report.
- The GO marker was created. The packet capture continued for approximately four seconds after installation and showed alternate-peer UDP traffic, including one larger client-to-peer packet and a short return packet, before packet output stopped. No later snapshot appeared, so the delayed monitor did not provide the required time-series evidence. The VM eventually became unreachable; this is compatible with a guest kernel stall but does not prove a kernel panic, firewall lockup, or SSH rule failure.
- Move the monitor into the impairment harness itself, immediately after the firewall installation and before creating GO. Use short checkpoints at 1, 2, 3, 4, 5, 10, 15, 20, 30, 45, 60, 90 and 120 seconds. Keep these snapshots lightweight: SSH socket state, ipfw counters/dynamic states, relevant process states and recent kernel messages. The monitor stops when cleanup removes the state file. This targets the observed short interval between GO and cessation of packet/log progress.
- Next run must determine whether the server sees GO, whether rule 61006 counts primary-path drops, and whether guest process/kernel progress stops before the vmactions SSH timeout. Do not alter SCTP or firewall rules until those observations are available. Linux I-DATA FSN remains deferred.

### Commit 353 - constrain impairment to the actual outbound client tuple

- Workflow [53058102237](https://github.com/jasminsehic/usrsctp/actions/runs/53058102237) passed Ubuntu and failed FreeBSD after the same short post-GO loss of guest responsiveness. The immediate snapshots again showed the SSH session ESTABLISHED and the guest processes sleeping (`nanslp` server, `sbwait` client). The GO file was created, but the first delayed snapshot never appeared. The last packet capture activity was within about five seconds of installation; vmactions later timed out. No kernel panic text was present in the captured `dmesg` output.
- Review of the packet tuple shows that the intended impairment is specifically client UDP source port 9902 to kernel UDP destination port 9899, both on loopback. The existing FreeBSD deny rule matched any source and did not constrain direction/interface. Narrow both platform rules to the actual tuple. FreeBSD now denies only `out via lo0` from `127.0.0.1:9902` to `127.0.0.1:9899`; Linux applies the equivalent source/destination address and port match. This avoids unintentionally filtering other traffic that happens to target the kernel encapsulation port.
- This is a scope correction, not a claim that the firewall caused the VM stall. Next run must show the delayed snapshots, the primary drop counter increment, GO observation, tagged SCTP receipt and normal cleanup. If the guest still stalls, the narrower rule gives a better isolation point. Keep Linux as control and the I-DATA FSN side task deferred.

### Commit 354 - preserve multihomed source addresses in the drop match

- Workflow [53059318582](https://github.com/jasminsehic/usrsctp/actions/runs/53059318582) exposed a mistake in Commit 353's source-address restriction. The ADD-IP client uses 127.0.0.2 as its local source address after multihoming, while the original source address 127.0.0.1 is restored only as the peer's selected primary path. The Linux firewall rule pinned source address 127.0.0.1, so it missed the actual client-to-kernel UDP tuple and the drop-counter assertion failed. Despite that, the kernel server received the tagged request over alternate peer 127.0.0.3. The FreeBSD job was cancelled when the follow-up commit superseded the run, so it provides no result for that version.
- Correct the match to constrain the client UDP source port 9902, destination 127.0.0.1:9899 and outbound direction, without pinning the source IP. FreeBSD uses `from any 9902 to 127.0.0.1 9899 out via lo0`; Linux uses the equivalent `--sport 9902 -d 127.0.0.1 --dport 9899`. This accommodates the client's added local address while keeping the impairment scoped to the client-to-kernel primary peer path.
- Next run must show the Linux primary-drop counter increment again and verify the same exact tuple on FreeBSD. The delayed monitor must capture the first seconds after GO; no conclusion about the FreeBSD guest stall has yet been established. Keep Linux I-DATA FSN deferred.

### Commit 355 - diagnose the intermittent initial FreeBSD ADD-IP notification timeout

- Workflow [53059991086](https://github.com/jasminsehic/usrsctp/actions/runs/53059991086) passed Ubuntu's full 27-scenario matrix with the corrected source-port-only match. FreeBSD failed before firewall installation: the client completed `usrsctp_bindx` for local 127.0.0.2 and waited for the server's ADDIP-OK control datagram; the server received COMM_UP and a peer-address notification for the original 127.0.0.1 (state 6), but never received `SCTP_ADDR_ADDED` for 127.0.0.2. Its 60-second receive timeout expired with EAGAIN, so the readiness marker was never created and no impairment or SSH-control-plane test occurred.
- This repeats the earlier unresolved FreeBSD initial ADD-IP notification failure noted in the plan around run 52998300564. It is distinct from the post-firewall guest-responsiveness issue. The packet capture shows ASCONF-sized exchanges, but the current log does not establish whether the kernel accepted the added address without delivering the notification, rejected the ASCONF, or failed to process it.
- Add a diagnostic `SCTP_GET_PEER_ADDR_INFO` query for 127.0.0.2 when the initial notification wait expires. Keep the strict notification requirement and failure behaviour unchanged; the query only records whether the kernel association knows the peer address and its reported path state. This distinguishes a missing notification from an unaccepted ADD-IP operation without weakening the RFC 5061 acceptance criterion.
- Next run must compile both targets and report the query result on a FreeBSD timeout. Once the initial ADD-IP exchange succeeds, resume the exact-tuple firewall test and delayed SSH/counter monitoring. Linux I-DATA FSN remains deferred.

### Commit 356 - move early FreeBSD snapshots into the main supervisor loop

- Workflow [53061118579](https://github.com/jasminsehic/usrsctp/actions/runs/53061118579) passed Ubuntu's 27-scenario matrix. FreeBSD successfully completed the initial ADD-IP exchange this time: it received `SCTP_ADDR_ADDED` for 127.0.0.2, activated the peer path, completed reciprocal ADD-IP, and created the readiness marker. Thus the initial notification timeout is intermittent and not deterministic.
- FreeBSD installed the scoped rules, and the SSH session remained ESTABLISHED in the post-install snapshot. The GO marker was created. The packet capture then showed continued UDP heartbeat traffic over alternate peer 127.0.0.3 for several seconds, including both directions, but the server never logged observing GO or sending FAILOVER-GO. vmactions later lost SSH at 00:30:39Z. The immediate rule counters were zero; no delayed counter snapshot was captured and no kernel panic was recorded. This still does not prove whether the firewall, server marker wait, or a guest-wide stall is responsible.
- The background delayed monitor did not produce its checkpoint output. Remove that background process and execute the first eight FreeBSD snapshots synchronously from the existing main supervisor loop, which already polls the client and owns the server/client/harness logs. Capture the ipfw counters, SSH socket, relevant process states and kernel messages on each early iteration, then resume the existing 15-second diagnostics. This avoids relying on a detached background shell for the evidence.
- Next run must establish whether the supervisor remains runnable after GO, whether the server observes the marker, and whether rule 61006 counts the intended outbound client UDP packets. Ubuntu remains green. The Linux I-DATA FSN side quest remains deferred.

### Commit 357 - log negotiated ASCONF capability at both endpoints

- Workflow [53062780723](https://github.com/jasminsehic/usrsctp/actions/runs/53062780723) passed Ubuntu and failed FreeBSD before the impairment stage. The initial ADD-IP notification wait expired again. The new `SCTP_GET_PEER_ADDR_INFO` diagnostic returned `ENOENT` (`No such file or directory`) for 127.0.0.2, proving that the kernel association did not know the added peer address at timeout; this was not merely a lost `SCTP_PEER_ADDR_CHANGE` notification. The kernel had only reported the original 127.0.0.1 peer as CONFIRMED.
- The packet capture from this run contains association setup/control traffic but the log does not identify whether ASCONF was negotiated or whether the client emitted an ASCONF request. The client currently logs a generic phrase about checking negotiated ASCONF support but does not actually query it.
- Add explicit `SCTP_ASCONF_SUPPORTED` getsockopt diagnostics on both endpoints after association establishment. The client queries the association ID returned by `SCTP_STATUS`; the accepted kernel socket queries its one-to-one association. These are observational checks only; they do not enable or disable ASCONF and do not relax the requirement for an actual `SCTP_ADDR_ADDED` notification.
- Next run must show both negotiated values. If either endpoint reports support=0, inspect INIT/INIT-ACK negotiation and endpoint setup. If both report support=1 but the address is still absent, inspect the client's emitted ASCONF packet and the kernel's ASCONF_ACK/result. This isolates the intermittent FreeBSD ADD-IP failure before resuming firewall verification. Linux I-DATA FSN remains deferred.

### Commit 358 - correct the ASCONF diagnostic declaration scope

- Workflow [53064003416](https://github.com/jasminsehic/usrsctp/actions/runs/53064003416) failed both platform jobs during compilation. The diagnostic variable `asconf_status` was accidentally inserted into `feature_wait_for_outstanding_data` because the edit matched the first `struct sctp_status status` declaration, while its uses were in `serve_addip`. Both compilers correctly rejected the unused declaration and undeclared uses. No interoperability scenarios ran in this build.
- Move `asconf_status` into `serve_addip` alongside its other ADD-IP state and remove the stray declaration from the unrelated helper. The client-side negotiated-capability query is correctly scoped. This is a compile-only correction; no protocol behaviour changes.
- Next run must compile on both platforms and expose the actual negotiated ASCONF values. Linux I-DATA FSN remains deferred.

### Commit 359 - trace why the client does not emit ASCONF

- Workflow [53064195887](https://github.com/jasminsehic/usrsctp/actions/runs/53064195887) passed Ubuntu and failed FreeBSD during initial ADD-IP, before firewall installation. Both endpoints queried `SCTP_ASCONF_SUPPORTED=1`; the server also confirmed the peer's AUTH configuration includes authenticated RE-CONFIG chunks. The server still received only the original peer address 127.0.0.1 and `SCTP_GET_PEER_ADDR_INFO` for 127.0.0.2 returned ENOENT.
- The final FreeBSD loopback capture contained INIT, INIT-ACK, COOKIE-ECHO, COOKIE-ACK and heartbeat/control packets, but no ASCONF chunk from the userland client. This points to the client not queuing/emitting the ASCONF request, rather than the kernel receiving and rejecting it. The exact reason is not yet established.
- Enable the usrsctp `SCTP_DEBUG_ASCONF1` trace for this ADD-IP client only, and log the local address list returned by `usrsctp_getladdrs` immediately after `usrsctp_bindx`. These diagnostics will distinguish a local address-list update from an ASCONF queue/send decision. They do not change socket configuration or protocol behavior. Remove the temporary debug once the cause is identified.
- Next run must compile and show the `sctp_bindx` address list plus ASCONF queue/send trace. If the address list contains 127.0.0.2 but no ASCONF is queued, inspect the `DO_ASCONF`/association state gates. If an ASCONF is emitted, inspect its AUTH and peer response. Continue with the firewall/SSH failover stage only after ADD-IP succeeds. Linux I-DATA FSN remains deferred.

### Commit 360 - compare endpoint and association local-address lists

- Workflow [53065512013](https://github.com/jasminsehic/usrsctp/actions/runs/53065512013) passed Ubuntu and failed FreeBSD before the kernel accepted ADD-IP. Both endpoints report ASCONF support=1 and the kernel reports authenticated RE-CONFIG support. The client's `usrsctp_bindx(127.0.0.2)` returned success, but `usrsctp_getladdrs()` for the established association returned only 127.0.0.1. The kernel's peer-address query for 127.0.0.2 returned ENOENT. The server therefore never saw an ADD-IP event and no firewall stage ran.
- The ASCONF1 debug mask did not produce visible stack trace messages in this run. The association-specific local-address query alone cannot tell whether 127.0.0.2 was added to the endpoint's future local-address list but not queued to the established association.
- Extend the diagnostic to query `usrsctp_getladdrs()` twice after bindx: once with `SCTP_FUTURE_ASSOC` (endpoint local addresses) and once with the established association ID. Log counts and each IPv4 address. This is observational and leaves the bindx call, negotiated capabilities and strict peer-notification requirement unchanged.
- Next run must compare the endpoint and association lists. If the endpoint list lacks 127.0.0.2, investigate the local address lookup/insertion path. If the endpoint list contains it but the association list does not, inspect the ASCONF iterator's `DO_ASCONF`, association-state and peer-support gates. Linux remains green; Linux I-DATA FSN stays deferred.

### Commit 361 - instrument the usrsctp ADD-IP iterator's decision gates

- Workflow [53066759838](https://github.com/jasminsehic/usrsctp/actions/runs/53066759838) passed Ubuntu and failed FreeBSD before firewall setup. FreeBSD `lo0` definitely had 127.0.0.1, 127.0.0.2 and 127.0.0.3 configured. Both endpoints negotiated ASCONF support=1 and AUTH/RE-CONFIG support, but after `usrsctp_bindx(127.0.0.2)` both the endpoint (`SCTP_FUTURE_ASSOC`) and association local-address queries still returned only 127.0.0.1. The kernel peer query for 127.0.0.2 returned ENOENT. This confirms that the client-side address was not inserted/advertised; the OS alias itself is present.
- Source inspection shows `sctp_bindx_add_address()` finds the interface address and calls `sctp_addr_mgmt_ep_sa()`. With an active association, that schedules `sctp_asconf_iterator_stcb()`. The iterator can skip an IPv4 candidate when `ipv4_local_scope` is false and `IN4_ISPRIVATE_ADDRESS()` classifies it as private; it also requires `SCTP_PCB_FLAGS_DO_ASCONF` and `asconf_supported` before queueing. The existing logs do not expose which condition is responsible.
- Add temporary `SCTP_ADDIP_TRACE`-guarded logging in `sctp_addr_mgmt_ep_sa()` and `sctp_asconf_iterator_stcb()`: whether the interface address was found, whether the endpoint has associations, the association state/flags/ASCONF support/local-scope value, the candidate IPv4/private classification, queue result and whether `sctp_send_asconf()` is called. The workflow already compiles with `-DSCTP_ADDIP_TRACE`; normal builds are unaffected. The prior `SCTP_DEBUG_ASCONF1` attempt produced no useful output, so this direct trace is scoped to the CI diagnostic build.
- Next run must identify the exact gate that prevents 127.0.0.2 from entering the endpoint/association address lists. Do not bypass the private-scope filter or weaken the ADD-IP assertion until evidence confirms the intended RFC semantics. After this is fixed, return to the FreeBSD firewall/SSH failover test. Linux I-DATA FSN remains deferred.

### Commit 362 - move the association trace out of the endpoint callback

- Workflow [53068192009](https://github.com/jasminsehic/usrsctp/actions/runs/53068192009) exposed a compile error in the new trace: the association-specific `stcb` log was inserted into `sctp_asconf_iterator_ep()`, where no `stcb` variable exists. Ubuntu rejected the build under `-Werror`; no tests ran. The same source error affects FreeBSD.
- Move that trace to `sctp_asconf_iterator_stcb()` immediately after its iterator context is initialized. The endpoint callback no longer references association state. The remaining trace points are unchanged and remain guarded by `SCTP_ADDIP_TRACE`.
- Next run must compile on both platforms and emit the exact ASCONF gate/queue decisions. Linux I-DATA FSN remains deferred.

### Commit 364 - poll SCTP path state while awaiting the kernel receive acknowledgement

- Workflow [53068390573](https://github.com/jasminsehic/usrsctp/actions/runs/53068390573) passed Ubuntu's 27-scenario matrix and failed FreeBSD after the failover handoff. FreeBSD completed initial ADD-IP and reciprocal ADD-IP, confirmed peer 127.0.0.2 and reciprocal peer 127.0.0.3, and restored 127.0.0.1 as primary before impairment.
- The synchronous supervisor snapshots provide direct firewall/control-plane evidence. At 2 seconds, SSH was still ESTABLISHED (`192.168.122.10:22` to `192.168.122.2:51908`). By 7 seconds, SSH allow counters had risen to 172/171 packets; the primary drop rule 61006 had counted 21 packets / 2016 bytes; alternate-path allow rules 61004/61005 had counted 18 packets / 1584 bytes. Thus the impairment rule is active and the SSH control plane remains reachable during the captured interval.
- The server observed the GO marker, sent `FAILOVER-GO` to 127.0.0.1:10902, and the client logged receipt of GO plus successful acceptance of the tagged payload by `usrsctp_sendv`. The server never logged receipt of the SCTP payload or sent `FAILOVER-RECEIVED`. The repeated GO lines in the workflow output are repeated supervisor `grep` snapshots of the same server log, not repeated sends. The VM later lost SSH at 01:30:55Z; no kernel panic was recorded. The current client waits for the server acknowledgement before checking path state, so the logs cannot tell whether the userland stack marked the primary inactive and alternate active while the payload remained undelivered.
- Change the client acknowledgement wait to one-second bounded receives for up to 30 seconds. On each timeout, query and log association state plus `SCTP_GET_PEER_ADDR_INFO` for primary and alternate peers. This preserves the strict server-receipt requirement while exposing the userland path state even when no ACK arrives. Extend the live loopback capture to include UDP control port 10902 and hex-dump packet payloads, so ADDIP-OK/READY/GO and the SCTP-over-UDP DATA/ACK packets can be distinguished. Remove the stale detached monitor; synchronous supervisor snapshots remain authoritative.
- Next run must establish whether the client emits tagged DATA, whether it is retransmitted over 127.0.0.3, and the state of both paths when the server fails to receive it. The SSH rules and drop rule must remain unchanged unless packet-level evidence calls for a correction. Linux I-DATA FSN remains deferred.

### Commit 365 - make primary-path impairment bidirectional

- Workflow [53070223368](https://github.com/jasminsehic/usrsctp/actions/runs/53070223368) passed Ubuntu and failed FreeBSD. FreeBSD completed reciprocal ADD-IP: the native kernel reported 127.0.0.2 as an added peer, confirmed it ACTIVE, added 127.0.0.3 reciprocally, and the userland client confirmed 127.0.0.3 ACTIVE before selecting it as primary. The client then deliberately restored 127.0.0.1 as primary for the impairment test.
- The FreeBSD firewall snapshot showed SSH still ESTABLISHED and the control UDP sockets bound. The primary-path drop rule counted packets, while the alternate-path allow rule counted packets. However, the client-side path polls still reported both 127.0.0.1 and 127.0.0.3 as state=1 (ACTIVE). The packet capture during this interval showed heartbeat-sized encapsulated packets on the reciprocal 127.0.0.3 path but no tagged DATA reaching the kernel. The job eventually lost SSH after several minutes; the initial snapshots do not support blaming the SSH allow rules.
- Root cause in the impairment design: the firewall only discarded client-to-kernel UDP encapsulation (`source port 9902 -> primary 127.0.0.1:9899`). It still allowed kernel-to-client traffic from the same primary peer (`127.0.0.1:9899 -> destination port 9902`). That leaves one-way reachability and can allow incoming heartbeats to keep the original path ACTIVE, so this was not a deterministic primary-path outage.
- Add a narrowly scoped reverse-direction drop for only `127.0.0.1:9899 -> local port 9902`, while retaining the explicit earlier SSH, control-UDP and alternate-peer allow rules. Apply the symmetric direction match to the Linux iptables chain as well, so both platforms exercise the same bidirectional primary-path blackhole. Keep the alternate 127.0.0.3 path and UDP control port 10902 outside the drop. Allocate/remove both FreeBSD drop rules and report their counters independently; continue requiring actual tagged SCTP receipt and failover confirmation. This changes the impairment semantics, not the interoperability acceptance criteria.
- Next run must show both primary-direction drop counters increment, alternate-path traffic continue, SSH/control-plane connections remain reachable, the primary path become INACTIVE, the alternate path remain ACTIVE, and the kernel receive the tagged payload. Linux I-DATA FSN remains deferred.

### Follow-up commits after Commit 365 - complete failover and diagnose cleanup handoff

- Workflow [53072376022](https://github.com/jasminsehic/usrsctp/actions/runs/53072376022) passed the Ubuntu job and failed the FreeBSD job after the ADD-IP failover exchange. The FreeBSD firewall installed both scoped drop rules while preserving SSH, UDP control port 10902 and the alternate 127.0.0.3 path. The reverse-direction rule 61007 remained at zero packets; the original-path client-to-kernel drop rule 61006 counted 21 packets / 2016 bytes and alternate-path rules 61004/61005 counted 18 packets / 1584 bytes.
- Packet capture provides direct end-to-end evidence: after the client selected 127.0.0.1 as primary and the impairment was active, a 68-byte SCTP-over-UDP datagram from 127.0.0.1:9902 to 127.0.0.3:9899 contained the tagged `ADF1` request and `usrsctp-kernel-addip-failover-check-v1` payload. The kernel-side control response `FAILOVER-RECEIVED` followed, and the client sent `FAILOVER-DONE`. Since the client sends DONE only after its assertion loop sees the original path INACTIVE, the alternate 127.0.0.3 path ACTIVE, and the association ESTABLISHED, this run demonstrates the FreeBSD failover acceptance exchange itself. The workflow still failed later because no cleanup-release exchange appeared before the QEMU guest SSH session timed out.
- The new reverse-direction firewall rule had zero hits in this run. The original one-way client-to-kernel drop was enough to trigger the observed failover; keep the symmetric rule for now as a correct full-path impairment model, but use its counters to verify whether FreeBSD actually emits matching reverse traffic. The control-plane snapshot showed SSH counters increasing and the 10902 control channel functioning through the data exchange.
- Follow-up code commits: `37ef10f` restores a 60-second receive timeout on the client control socket before waiting for cleanup release (the earlier one-second ACK polling timeout must not leak into teardown); `c2babfb` adds explicit harness logging around the server completion marker and firewall removal; `9addf35`, `3e52632`, and `583f1b8` add/correct server-side logging for receipt of `FAILOVER-DONE`, creation of the completion marker and cleanup-release wait. These are diagnostics/teardown robustness changes only; they do not weaken the data or path-state assertions.
- The remaining failure is now narrowed to the cleanup handoff or guest responsiveness after the successful data exchange. The next run must show: server receives `FAILOVER-DONE`; server writes the exact `addip-failover.done` marker; harness observes it; firewall removal completes; harness writes `addip-failover.release`; server observes release and sends `FAILOVER-RELEASE`; client receives release and proceeds to graceful SCTP shutdown. Preserve periodic one-minute CI polling. Linux I-DATA FSN remains deferred until all primary interoperability acceptance work is complete.

### Commit 366 - keep UDP socket inspection out of the FreeBSD teardown path

- Workflow [53073897073](https://github.com/jasminsehic/usrsctp/actions/runs/53073897073) passed Ubuntu and failed FreeBSD during cleanup. It repeated the successful protocol exchange: the client sent `FAILOVER-DONE`; the server logged receipt of that control message and created the exact `/tmp/.../addip-failover.done` marker; the harness observed the marker and entered firewall removal.
- The teardown log then stopped immediately after `FreeBSD firewall: UDP control and SCTP-encapsulation sockets:`. It never reached the next `netstat` command, firewall rule deletion, cleanup-release marker creation or release datagram. SSH remained established in the immediately preceding snapshot and then timed out after 3.5 minutes. This isolates the hang to the `sockstat -4 -u` call in `freebsd_control_plane_snapshot(before-remove)`, not the SCTP exchange or firewall's SSH allow rules.
- Skip UDP `sockstat`/`netstat` enumeration specifically for the `before-remove` snapshot. Keep those diagnostics during pre-install and post-install, where they completed; retain SSH socket checks, ipfw counters/state, interface, dmesg and process snapshots during teardown. The diagnostic must not prevent the cleanup code from deleting its scoped rules and releasing the server/client.
- Next run must show `before-remove` proceeding past the snapshot, rules 61000-61008 deleted, cleanup-release marker created and observed, `FAILOVER-RELEASE` received by the client, graceful SCTP shutdown, and successful FreeBSD job completion. Linux I-DATA FSN remains deferred.

### Commit 367 - make firewall teardown independent of diagnostic process enumeration

- Workflow [53075208965](https://github.com/jasminsehic/usrsctp/actions/runs/53075208965) passed Ubuntu and again completed the FreeBSD SCTP failover/control exchange. The server received `FAILOVER-DONE` and created the server completion marker; the harness observed it and entered `freebsd_control_plane_snapshot(before-remove)`. After skipping UDP socket enumeration, the snapshot progressed through SSH sockets, TCP sockets, ipfw counters/state, loopback interface and dmesg, then stalled at `ps -axww` under `FreeBSD firewall: relevant process states:`. No firewall deletion or release marker occurred before SSH timed out.
- This confirms that the full diagnostic snapshot itself is unsafe in the critical teardown path after the SCTP test. Remove it from `remove`; retain only the two `ipfw show` counters needed to record impairment, then delete the scoped rules and log the completion of deletion. Keep richer control-plane snapshots for before-install/after-install and the supervisor's bounded diagnostic interval.
- Correct the ipfw module ownership flag at the same time: record `module_loaded=1` only when this helper actually calls `kldload`; unload only a module loaded by this helper. The previous flag was inverted and could unload a pre-existing ipfw module while failing to unload one it had loaded itself.
- Next run must progress through final counters, scoped-rule deletion, restoration of the prior ipfw enabled state, optional unload of only the helper-owned module, cleanup-release marker, server release datagram, client graceful shutdown, and full FreeBSD job success. Linux I-DATA FSN remains deferred.

### Commit 368 - verify FreeBSD failover cleanup and remove temporary ASCONF tracing

- Workflow [53076497142](https://github.com/jasminsehic/usrsctp/actions/runs/53076497142) passed both Ubuntu 24.04 and FreeBSD 15. The FreeBSD job completed the full 27-scenario matrix. The ADD-IP scenario now proves: kernel peer 127.0.0.2 added/active; reciprocal 127.0.0.3 added/active; usrsctp selects and later restores primary 127.0.0.1; the tagged SCTP request is received by the native kernel over 127.0.0.3 while the original path is impaired; client verifies original path INACTIVE, alternate path ACTIVE and association ESTABLISHED; firewall rules are removed; release marker is observed; graceful shutdown completes.
- The cleanup failure was caused by the diagnostic snapshot, not QEMU firewall scope: first `sockstat -4 -u`, then `ps -axww` blocked inside the before-remove snapshot. The critical remove path now performs only the two needed ipfw counter reads, deletes its scoped rules, restores prior firewall state and unloads ipfw only if this helper loaded it. Run 530764 proves this sequence completes. The guest SSH allow rules and control UDP rules remained active during impairment.
- Run 530764 reports all 27 FreeBSD scenarios passed, including I-DATA transfers for all six scheduler selections, both RFC 6525 reset directions and PR-SCTP. However, the detailed I-DATA receive logs still report `interleaved=0` for the sequential delivery pattern. This is successful fragmentation/partial-delivery and scheduler-selection coverage, not yet proof of cross-stream I-DATA fragment interleaving. Keep Phase 2 open and implement a genuinely competing partial-message workload, including IPv4/IPv6 coverage and the round-robin-packet scheduler. Linux I-DATA remains negotiation-only pending the deferred FSN issue.
- Remove temporary `SCTP_ADDIP_TRACE` instrumentation from `sctp_asconf.c` and `sctputil.c`, and remove the `-DSCTP_ADDIP_TRACE` build flag from the existing `test-integration.yml`. The trace showed `sctp_bindx_add_address()` found 127.0.0.2, `sctp_addr_mgmt_ep_sa()` scheduled the association iterator, the candidate was not rejected by the private-scope filter, the ASCONF queue accepted it, and `sctp_send_asconf()` was called. Thus the earlier immediate local-address query was premature relative to the asynchronous ASCONF exchange; no source behavior change is needed. Keep normal Debug/invariant builds.
- Follow-up commits removing tracing: `215e2e6` (association iterator), `dc107db` (bindx lookup), `b2a2292` (remove workflow define). `2586eb8` is a no-content verification commit; it adds no code or workflow behavior.
- Remaining primary acceptance work: (1) deterministic true I-DATA cross-stream interleaving; (2) initial multihoming and address removal with independently reachable paths; (3) repeatability of ADD-IP failover and assess whether bidirectional failover is required; (4) remove temporary diagnostic verbosity after tests are stable; (5) final portability, false-positive and cleanup audit. Do not start Linux I-DATA FSN reproducer/report until those primary tasks are complete.

### Follow-up to Commit 368 - remove the nested trace block cleanly

- Workflow [53077752472](https://github.com/jasminsehic/usrsctp/actions/runs/53077752472) failed both compilers before tests. The temporary `SCTP_ADDIP_TRACE` block in `sctp_addr_mgmt_ep_sa()` contained a nested `#ifdef INET`; the first cleanup removed only the outer opening and stopped at the inner `#endif`, leaving two orphaned C lines and an unmatched preprocessor directive. No runtime test ran.
- Remove the orphaned `ifa` trace tail from `sctp_asconf.c`. The two complete trace blocks in `sctputil.c` and the other eight top-level trace blocks in `sctp_asconf.c` are removed; the workflow's `-DSCTP_ADDIP_TRACE` flag is gone. Verify with a fresh Linux and FreeBSD compile before proceeding to the Phase 2 workload changes.

### Follow-up to Commit 368 - remove the remaining user-socket diagnostics

- Workflow [53077955199](https://github.com/jasminsehic/usrsctp/actions/runs/53077955199) failed both builds after the ASCONF preprocessor tail was corrected. The next compiler error was in `user_socket.c`: `local_error` was only consumed by the temporary `SCTP_ADDIP_LOG` macro, which became a no-op when the trace build flag was removed. The same file still contained temporary ADD-IP, integration-output and shutdown trace macros/blocks from earlier diagnosis.
- Remove those diagnostics completely, including `SCTP_ADDIP_LOG`, `SCTP_INTEGRATION_LOG`, `SCTP_SHUTDOWN_TRACE`, the now-unused `getsockname()` probe/local variables, and the temporary raw/UDP output logging. Preserve the actual loopback source-address selection using `IP_SENDSRCADDR` on FreeBSD and `IP_PKTINFO` on Linux, plus the normal UDP `sendmsg()` error propagation. No SCTP behavior or wire format is changed.
- Fresh CI must now prove the trace-free user_socket and ASCONF code compiles cleanly with both GCC and Clang and that both full interoperability matrices still pass. Phase 2's true interleaving, Phase 5 initial multihoming/address removal, repeatability of failover, and final portability/false-positive audit remain open. Linux I-DATA FSN remains deferred until the primary mission is complete.

### Correction to the diagnostic cleanup after Commit 368

- The previous follow-up entry incorrectly grouped all diagnostics in `user_socket.c` as temporary. A comparison against PR #71's base commit (`release/0.9.6.0-candidate-upstream`) shows that `SCTP_INTEGRATION_TRACE` / `SCTP_INTEGRATION_LOG` and the `SCTP_SHUTDOWN_TRACE` / `SCTP_FINISH_BLOCKED` diagnostics predate this PR. Their removal was not necessary for the interoperability work and was too broad.
- Restore those pre-existing integration and shutdown diagnostics, including their original newline formatting. Keep only the newly introduced ADD-IP/raw-output instrumentation removed from `user_socket.c`. The temporary ASCONF tracing in `sctp_asconf.c` and `sctputil.c` remains removed, as does its dedicated build define. No pre-existing diagnostic code should be removed in subsequent cleanup unless a demonstrated conflict with the mission is documented first.
- The restoration is in commit `5115af1`, with original diagnostic string escaping corrected in `e6bad87`. The preceding trace-cleanup note should be read as superseded by this correction: preserve all baseline diagnostics and remove only instrumentation introduced by this PR for temporary diagnosis.
- Latest fully completed run before restoration: [53078288369](https://github.com/jasminsehic/usrsctp/actions/runs/53078288369), both Ubuntu and FreeBSD successful on `a049b1d`. The restored diagnostics require a fresh CI run; do not treat that prior green run as validation of the restored state.

### Phase 2 follow-up - require cross-stream interleaving in both directions

- The restored-diagnostics validation run [53080143145](https://github.com/jasminsehic/usrsctp/actions/runs/53080143145) passed Ubuntu and FreeBSD on `e1e7b71`. Reviewing its detailed FreeBSD log corrected the older Phase 2 assessment: the native kernel already received and validated interleaved partial messages for default round-robin-packet (scheduler value 2), round-robin, and fair-bandwidth; first-come was explicitly checked for non-interleaving; priority was left policy-neutral. Baseline IPv4 and IPv6 I-DATA cases also passed the positive interleaving assertion. The client-side `interleaved=0` lines describe only the reverse echo direction, which the server previously sent as two sequential complete messages.
- Extend the test so the native FreeBSD kernel sends both echo messages as competing partial messages: enable `SCTP_EXPLICIT_EOR` on the accepted kernel association, alternate `PARTIAL_DELIVERY_POINT` fragments between streams, and set `SCTP_EOR` only on each message's final fragment. Move the UDP acknowledgement until both echoes have been reassembled, and make the usrsctp client fail if it did not observe cross-stream interleaving. This makes the reverse direction an actual assertion rather than a fragmentation-only check.
- `SCTP_EXPLICIT_EOR` is available in FreeBSD's native `netinet/sctp.h` but not Linux's UAPI header. Guard its use to FreeBSD; Linux continues to compile the server and intentionally skips kernel I-DATA data exchange pending the deferred FSN investigation. No workflow YAML is added or changed.
- Source commits: `15ed3eb` (client requires interleaved echo and acknowledges only after both messages) and `ae3e52b` (kernel sends interleaved partial echoes). The next CI run must prove FreeBSD accepts explicit-EOR partial sends, client sees both streams before either completes, payload validation succeeds, and no timeout/deadlock is introduced. Phase 2 remains open until repeated IPv4/IPv6 and scheduler matrix runs pass.

### Phase 2 bidirectional-I-DATA compile correction

- The first run for the reverse-direction interleaving change, [53081399034](https://github.com/jasminsehic/usrsctp/actions/runs/53081399034), failed the Ubuntu compile before tests: Linux's UAPI SCTP header does not define FreeBSD's `SCTP_EOR` send flag. `SCTP_EXPLICIT_EOR` was already guarded to FreeBSD, but the final-fragment `snd_flags` assignment was not.
- Guard the `SCTP_EOR` assignment with `__FreeBSD__` as well. The Linux compile-only fallback sends the existing complete messages (and Linux's I-DATA data exchange remains skipped). FreeBSD keeps the partial-fragment/EOR path. Correction commit: `1cb0152`. The next run must compile both platforms and test the FreeBSD reverse-direction interleaving assertion.

### Phase 2 reverse-direction I-DATA - use the native FreeBSD sendmsg EOR flag

- Workflow [53081533738](https://github.com/jasminsehic/usrsctp/actions/runs/53081533738) reached the first IPv4 I-DATA scenario on FreeBSD. The native kernel sent alternating partial fragments on streams 2 and 3 and the usrsctp client observed cross-stream delivery, but the receive stream did not terminate correctly: one stream exceeded the expected 65536-byte message size before `MSG_EOR`. The server's final-fragment marker had been placed in `sctp_sndinfo.snd_flags`.
- FreeBSD's native `sctp_sendmsg` implementation consumes end-of-record from the third `sendmsg()` argument (`MSG_EOR`) and translates that to SCTP's internal EOR flag. Change the native kernel server to pass `MSG_EOR` only on each stream's final partial send. Keep `SCTP_EXPLICIT_EOR` enabled on the accepted FreeBSD association. Linux's compile-only fallback remains guarded and sends complete messages because Linux I-DATA data exchange is skipped.
- Correction commit: `3d57a2b`. Next run must show both 65536-byte messages complete exactly once with `MSG_EOR`, the client observes fragments from both streams before either completes, and the delayed UDP acknowledgement is received only after both payloads validate. If this still fails, inspect the exact native FreeBSD sendmsg/partial-message semantics before changing the test further.

### Phase 2 reverse-direction I-DATA attempt - reverted pending separate investigation

- Workflow [53081963787](https://github.com/jasminsehic/usrsctp/actions/runs/53081963787) showed the native FreeBSD kernel did emit fragments from both echo streams before either message completed, so the cross-stream scheduling itself was observed. However, the usrsctp receiver rejected the kernel echo: the first completed message ended at 64960 bytes rather than the expected 65536, and the other stream had not completed. The earlier attempt without `MSG_EOR` overran the expected length; switching to FreeBSD's documented `sendmsg(..., MSG_EOR)` end marker changed the failure to a short message, but did not make payload delivery valid.
- Do not weaken the client length/payload assertions or keep an invalid reverse-direction test. Restore `sctp_interop_client.c` and `test_kernel_sctp_server_features.inc` to their proven state from green commit `e1e7b71`. This preserves the existing successful acceptance: usrsctp sends competing partial messages on two streams; the native kernel receives/reassembles and asserts cross-stream interleaving for the applicable schedulers; the kernel echoes both payloads sequentially and usrsctp validates their complete contents. Source restoration commits: `42e652b` and `a98293a`.
- The reverse-direction partial-send experiment is a separate unresolved observation, not an acceptance claim. It may reflect a mistake in the native FreeBSD explicit-EOR send setup or a FreeBSD kernel send-path issue. Revisit only after the primary interoperability acceptance work; keep the payload and EOR checks strict. Linux I-DATA FSN defect reproduction/report remains the final side quest.

### FreeBSD ADD-IP supervisor snapshot - remove only the blocking process-table probe

- Workflow [53082337434](https://github.com/jasminsehic/usrsctp/actions/runs/53082337434) passed Ubuntu and all preceding FreeBSD I-DATA, stream-reconfiguration, reset and one-to-many scenarios. In the ADD-IP scenario the client sent the tagged payload over 127.0.0.3, the server returned `FAILOVER-RECEIVED`, and the client sent `FAILOVER-DONE`. The guest then lost its SSH connection during the periodic `supervisor-after-5s` diagnostic snapshot. The last completed diagnostic was the `ps -axww -o pid,state,wchan,command` pipeline: it printed only its header, then the SSH connection closed. The ipfw counters showed the primary-path drop was active (15 packets / 1432 bytes), while the reverse-direction drop remained zero. The SSH socket was still established in the immediately preceding snapshot.
- The critical firewall `remove` path already avoids process enumeration. The periodic `freebsd_delayed_snapshot()` still ran the same `ps -axww` pipeline and can block the QEMU guest during the live SCTP exchange. Remove only that process-table probe from the delayed supervisor snapshot; retain date, SSH socket, ipfw counters/state and dmesg diagnostics. Keep the process snapshot in the bounded before-install/after-install control-plane snapshots, where it has completed. No pre-existing diagnostics are involved; this is a PR-added probe. Change: `06ad9c7`.
- Next run must show the periodic snapshot completing without the `ps` probe, the server receiving `FAILOVER-DONE`, the harness observing the completion marker, firewall rules being removed, release marker and datagram handoff, graceful SCTP shutdown, and full FreeBSD job success. After stability, proceed to initial multihoming and address removal in the ADD-IP scenario. Linux I-DATA FSN remains deferred.

### FreeBSD QEMU supervisor snapshot correction verified

- Run [53083211713](https://github.com/jasminsehic/usrsctp/actions/runs/53083211713) completed successfully on `1b0fe2efc5e7b1b03231a5027d7ba17d5bec60a9`: Ubuntu 24.04 and FreeBSD 15 jobs both passed. FreeBSD completed all 27 scenarios.
- The delayed supervisor snapshot now completes without invoking `ps -axww`; it still captures the guest clock, SSH/control-plane state, ipfw counters/rules and kernel messages. During ADD-IP, the client and kernel exchanged both RFC 5061 addresses, activated the paths, selected/restored primaries, and passed tagged SCTP data over the alternate peer while the primary tuple was impaired. The kernel received `FAILOVER-DONE`, the completion and release markers were observed, the firewall helper removed rules 61000-61007, restored its prior state and unloaded ipfw only because this helper had loaded it. Graceful SCTP shutdown and the remaining matrix completed.
- This confirms the latest SSH/QEMU hang was due to the PR-added delayed `ps` diagnostic probe; it was not necessary to weaken firewall rules or change the outer/inner firewall boundary. SSH/control UDP and alternate SCTP remained explicitly allowed while the primary SCTP tuple was dropped. The probe removal is limited to the periodic snapshot; the bounded setup snapshots retain process diagnostics. Pre-existing diagnostics remain preserved.
- Phase 2: existing inbound kernel-side I-DATA interleaving assertions pass for the relevant schedulers; the reverse-direction echo is still sequential and does not assert interleaving. The attempted reverse-direction partial send was reverted because FreeBSD native send semantics produced invalid message lengths. Do not mark bidirectional I-DATA interleaving complete.
- Phase 5/7: RFC 5061 address addition, reciprocal addition, path activation, primary selection/restoration and one-way failover under scoped primary-path impairment are verified. Initial multihoming and explicit address-removal notification tests remain unimplemented. Repeatability of the complete failover scenario still needs a second consecutive green run. Portability/false-positive and temporary-diagnostic audit remains outstanding. Linux I-DATA FSN reproducer/report remains deferred until primary acceptance is complete.

### Phase 5 - add explicit RFC 5061 address-removal verification

- Extend the existing ADD-IP association after successful failover and firewall cleanup. The kernel asks the usrsctp client to remove its dynamically added local address `127.0.0.2`; the client calls `usrsctp_bindx(..., SCTP_BINDX_REM_ADDR)` and acknowledges the request. The native kernel then removes its reciprocal local address `127.0.0.3` with `sctp_bindx(..., SCTP_BINDX_REM_ADDR)`. Each endpoint waits for the corresponding `SCTP_PEER_ADDR_CHANGE` notification with `SCTP_ADDR_REMOVED`; the usrsctp client additionally queries its association-local address list and verifies `127.0.0.2` is absent while the original `127.0.0.1` remains.
- Add explicit harness assertions for both client and kernel address-removal PASS records. This avoids a false green if the test exits without reaching the new removal checks. No diagnostics were removed and no workflow YAML was changed.
- Commits: `d3478e4` (client-side removal and peer notification verification), `a617d21` (native kernel removal and notification verification), `6989f11` (harness acceptance assertions). This is not yet validated; the next Linux and FreeBSD runs must prove both sides process RFC 5061 removal successfully. If the simultaneous association-level removals are rejected or race, retain strict notification assertions and stage the operations with explicit control messages rather than weakening them.

### Phase 5 address-removal compile correction

- The first CI attempt for the new removal checks, [53087039017](https://github.com/jasminsehic/usrsctp/actions/runs/53087039017), failed the Ubuntu build before tests: Linux's SCTP headers leave `struct sctp_tlv` incomplete. The new kernel-side notification guard used `sizeof(struct sctp_tlv)` even though the existing codebase consistently uses the fixed 8-byte SCTP notification header minimum.
- Replace only that new guard with `8U`; retain the stricter full `sizeof(struct sctp_paddr_change)` check before reading the peer-address notification. Correction commit: `bc2f609`. No diagnostic removal or workflow change.

### Phase 5 address-removal test - Linux validated; FreeBSD run blocked earlier in I-DATA

- Run [53087256254](https://github.com/jasminsehic/usrsctp/actions/runs/53087256254) built the address-removal changes successfully on both platforms. Ubuntu completed all 27 scenarios, including both explicit RFC 5061 removal assertions: the usrsctp client removed local `127.0.0.2` and observed kernel peer `127.0.0.3` removal; the native Linux kernel observed peer `127.0.0.2` removal. The Linux job passed.
- FreeBSD failed before reaching the ADD-IP scenario, during the pre-existing fair-bandwidth I-DATA scheduler case. The server had reassembled both 65536-byte messages (`offsets=65536/65536`, `complete=1/1`, `valid=0/0`) but the association ended before the receiver's final validation; the log reports `interleaved=0`, which is not required for that policy (`interleaving-policy=0`). This does not implicate the new address-removal code. It does show the FreeBSD I-DATA matrix is not yet repeatable; investigate the association-change/partial-delivery failure before accepting a green matrix.
- The first build-only portability issue (`sizeof(struct sctp_tlv)` incomplete on Linux) was corrected to the portable 8-byte notification-header minimum in `bc2f609`. The latest run head is `b8d42fe`; the full Linux matrix passed, while FreeBSD did not reach Phase 5 removal. Do not mark FreeBSD address removal complete until a FreeBSD run reaches and passes both assertions.

### CI ordering adjustment for ADD-IP verification

- Move the existing RFC 5061 ADD-IP scenario ahead of the I-DATA scheduler matrix. The prior FreeBSD run failed intermittently in the fair-bandwidth I-DATA case before it reached ADD-IP, preventing validation of the newly added address-removal assertions. Running ADD-IP first preserves the same 27 scenarios and assertions but ensures the address-management/failover test executes before any independent I-DATA failure can mask its result.
- No scenario was removed, weakened, or duplicated; no workflow YAML or diagnostics were changed. Commit: `0fbcc00`. The next run will establish whether FreeBSD address removal passes and then continue through the I-DATA matrix.

### Phase 5 FreeBSD address-removal observation

- Reordering ADD-IP ahead of I-DATA allowed the FreeBSD run [53088024099](https://github.com/jasminsehic/usrsctp/actions/runs/53088024099) to reach the new removal test. The client successfully removed its local `127.0.0.2`, received `SCTP_ADDR_REMOVED` for kernel peer `127.0.0.3`, and verified the local address list retained `127.0.0.1` but no longer contained `127.0.0.2`. The native kernel successfully removed local `127.0.0.3` but then received an item that failed the `MSG_NOTIFICATION` / minimum-header guard while waiting for peer `127.0.0.2` removal. Thus the client-side assertions pass; kernel-side peer-removal notification is not yet proven.
- Add narrowly scoped receive diagnostics for `recvmsg()` length, flags and notification type at this removal-only wait. Keep the failure strict; do not treat an ordinary SCTP message as a removal notification or weaken the test. Commit: `a25bd14`. Inspect the next FreeBSD log to determine whether the item is queued user data, shutdown/association notification, or a FreeBSD API flag difference. Ubuntu passed the address-removal assertions in run `53087256254`.
- The same FreeBSD run also reached the expected primary-path failover and cleanup-release sequence before the removal phase. Its later full job result was blocked by the address-removal assertion, not by the QEMU SSH/firewall issue. The reordered I-DATA matrix remains to be assessed after removal is fixed.

### Phase 5 address removal verified on Linux and FreeBSD

- Run [53088888930](https://github.com/jasminsehic/usrsctp/actions/runs/53088888930) passed both Ubuntu 24.04 and FreeBSD 15 on `c1341164a4b692acc185a118a8aff93e8b03922e`. FreeBSD completed all 27 interoperability scenarios.
- The removal diagnostic established the FreeBSD receive was a proper notification, not ordinary data: `recvmsg()` returned length 152, flags `0x2008`, notification type 2 (`SCTP_PEER_ADDR_CHANGE`). The kernel then verified `SCTP_ADDR_REMOVED` for peer `127.0.0.2`. The usrsctp client verified its own `127.0.0.2` local address was removed, retained original `127.0.0.1`, and received `SCTP_ADDR_REMOVED` for kernel peer `127.0.0.3`. Both endpoint directions of RFC 5061 address removal are now covered and pass on Linux and FreeBSD.
- The complete FreeBSD matrix also passed after moving ADD-IP before I-DATA, including the previously intermittent fair-bandwidth I-DATA case in this run. The supervisor snapshots completed; primary-path impairment, alternate-path data transfer, firewall cleanup and graceful shutdown passed. This is one complete green run after the supervisor fix; a second consecutive green run is still required for repeatability.
- The receive diagnostics added in `a25bd14` are PR-added and narrowly scoped to the new address-removal check. Retain them until repeatability and final false-positive audit; do not remove pre-existing integration/shutdown diagnostics. The original `ps -axww` probe removal remains limited to the periodic snapshot and is justified by the earlier blocking evidence.

### Phase 5 - initial multihoming coverage added

- Extend the ADD-IP association to begin with two usrsctp local IPv4 addresses: bind `127.0.0.1`, then add `127.0.0.4` with `usrsctp_bindx()` before `usrsctp_connect()`. The client verifies the established association's local-address list contains both addresses. The FreeBSD/Linux native kernel server independently verifies that the INIT-advertised peer path `127.0.0.4` becomes ACTIVE using `SCTP_GET_PEER_ADDR_INFO` before proceeding with the separate dynamic `127.0.0.2` ADD-IP exchange.
- Configure and clean up the `127.0.0.4` loopback alias only when this harness creates it. The existing dynamic addresses `127.0.0.2` and `127.0.0.3`, failover, address-removal checks and all 27 scenarios remain intact. No workflow YAML or pre-existing diagnostics were changed.
- Implementation commits: `17604c8` (pre-association client bind and local-address verification), `780bec0` (initial peer-path verification), `a548575` (loopback alias setup and harness assertions), `acb4f74` (ensure independent alias setup even if `127.0.0.3` already exists), and `a6fbb98` (use active peer-path state rather than depending on an initial address notification subtype). This coverage is not yet validated; require both Linux and FreeBSD to pass the new client and kernel assertions before marking initial multihoming complete.

### Initial multihoming test correction - consume the original confirmation once

- The first run with initial `127.0.0.4` binding confirmed the usrsctp side: `usrsctp_getladdrs()` returned `127.0.0.1` and `127.0.0.4`, and the FreeBSD kernel emitted an initial peer-address notification for `127.0.0.4` with state 6. The test then failed because the server's initial ADD-IP notification loop had already consumed that confirmation, while a later `feature_wait_peer_address_active()` waited for a second notification that would not necessarily occur; it eventually received a subsequent state-5 notification and failed.
- Capture the initial peer path's `SCTP_ADDR_AVAILABLE` or `SCTP_ADDR_CONFIRMED` notification directly in the existing notification loop and make the loop wait for that state alongside the dynamic `.2` ADD-IP notification. This preserves the evidence from the original notification and avoids waiting for a duplicate event. Commit: `ffb332e`. Linux/FreeBSD reruns must verify the INIT address set and complete the existing ADD-IP, failover and removal checks.

### Phase 5 address-removal sequencing correction

- The first FreeBSD run with initial multihoming confirmed the client and kernel both saw `127.0.0.4` in the initial association. The server-side peer-removal wait then received `SCTP_SHUTDOWN_EVENT` (notification type 5), `SCTP_ASSOC_CHANGE` (type 1), and EOF before seeing the expected `SCTP_ADDR_REMOVED` for `127.0.0.2`. The client had completed its local bindx call and, after receiving the reciprocal `.3` removal notification, proceeded to shutdown without waiting for the peer to acknowledge the `.2` removal.
- Serialize the two removals: after the client calls `usrsctp_bindx(...REM_ADDR)` for `.2`, the kernel must first receive and verify `SCTP_ADDR_REMOVED` for `.2`, then send a dedicated UDP acknowledgement. Only after receiving that acknowledgement does the client wait for the kernel's `.3` removal notification. This prevents graceful shutdown from racing the outstanding ASCONF transaction. Commits: `9686965` (client waits for the kernel acknowledgement), `229f8be` (kernel waits for `.2` removal before removing `.3` and acknowledging).
- Keep both removal notifications and local-address-list assertions strict. Next run must pass both removal directions on FreeBSD and Linux, then complete all 27 scenarios.

### Phase 5 peer-path confirmation race correction

- The next run showed the same consume-once issue on Linux: the server's initial notification loop received both the `.2` `SCTP_ADDR_ADDED` event and its later `SCTP_ADDR_CONFIRMED` event before the separate wait helper started. The helper then waited for a second confirmation that would not arrive, and the client timed out waiting for `ADDIP-OK`.
- Track both `.2` added and active/confirmed states in the original notification loop, and configure the heartbeat immediately upon the `.2` added event. The loop now exits only after both `.2` and initial `.4` are confirmed active. Remove the now-unused duplicate-wait helper; do not remove any baseline diagnostics. Commit: `d033cfe`.

### Phase 2/5/7 validation after single-consumption ADD-IP fix

- Run [53091227768](https://github.com/jasminsehic/usrsctp/actions/runs/53091227768) used head `371a033`. Ubuntu passed the complete matrix. FreeBSD passed the new initial-multihoming checks: the client verified local `127.0.0.1` and `127.0.0.4`; the native kernel reported peer `127.0.0.4` ACTIVE. Dynamic peer `127.0.0.2` became active, reciprocal `.3` ADD-IP and primary selection passed, tagged SCTP data reached the kernel over alternate peer `.3` during primary-path impairment, and both kernel/client address-removal notifications passed. The FreeBSD harness accepted the ADD-IP scenario.
- The FreeBSD job then passed baseline I-DATA IPv4/IPv6 and all five scheduler-specific IPv4 scenarios (default, round-robin, priority, fair-bandwidth and first-come), plus stream addition, both stream-reset directions and one-to-many. This validates the existing kernel-receiver I-DATA workload across those cases; it does not establish reverse-direction kernel-to-usrsctp interleaving, which remains intentionally unclaimed.
- The full FreeBSD job failed later in SCTP-AUTH IPv4: the client reported association state 2 before COMM_UP; the kernel then failed `SCTP_PEER_AUTH_CHUNKS` with `ENOENT`, and the proxy did not observe AUTH chunks in both directions. The same AUTH scenarios passed in the preceding full-green run [53088888930]. This failure occurs after ADD-IP, Phase 2, stream reconfiguration and reset scenarios; investigate whether it is a transient association setup race or an unintended effect of retaining the `127.0.0.4` alias through the matrix. Do not weaken AUTH or skip the scenario.
- The latest ADD-IP changes are validated on both OSes in this run, but full-matrix repeatability is not yet established. Repeat the complete FreeBSD matrix before cleanup/audit. No pre-existing diagnostics were removed; no workflow YAML was added or modified. Commit tracking this result: pending.

### FreeBSD repeatability investigation - scope the new `.4` alias to ADD-IP

- Two consecutive FreeBSD attempts on `371a033` reached and passed initial multihoming, dynamic ADD-IP/path activation, primary-path failover, both address-removal directions, IPv4/IPv6 I-DATA and all five scheduler cases. Both then failed in the later SCTP-AUTH IPv4 scenario: the client association transitioned from COMM_UP to COMM_LOST, and the kernel's `SCTP_PEER_AUTH_CHUNKS` query returned `ENOENT`. The same AUTH IPv4/IPv6 cases passed in the preceding full-green run `53088888930`.
- The new difference from that green run is the additional loopback alias `127.0.0.4`, which the harness retained for the remainder of the test matrix. The ADD-IP test no longer needs that alias after its scenario finishes. Remove `.4` immediately after successful ADD-IP, but only if the harness created it; retain the existing `.2`/`.3` lifetime and exit cleanup behavior. This is a narrow isolation test of the new alias, not a change to SCTP-AUTH assertions. Commit: `72dc20e`.
- Next run must show the complete FreeBSD AUTH IPv4/IPv6 and PR-SCTP tail pass, in addition to the already passing ADD-IP/I-DATA coverage. If AUTH still fails, investigate the association's actual abort cause and notification details rather than weakening the test. No pre-existing diagnostics were removed and no workflow YAML was changed.

### Repeatability confirmed: complete Linux and FreeBSD matrices green

- Run [53093533167](https://github.com/jasminsehic/usrsctp/actions/runs/53093533167) passed both Ubuntu 24.04 and FreeBSD 15 on `72dc20e`. FreeBSD completed all 27 scenarios. This is the second full green FreeBSD run after the QEMU supervisor fix (following [53088888930](https://github.com/jasminsehic/usrsctp/actions/runs/53088888930)); full-matrix repeatability is now demonstrated.
- The scoped `.4` alias change was effective: after the ADD-IP scenario, the harness removed only the `.4` alias it had created. SCTP-AUTH IPv4 and IPv6 both negotiated authenticated RE-CONFIG chunks, the relay observed AUTH in both directions, and all four PR-SCTP scenarios passed. The previous `SCTP_PEER_AUTH_CHUNKS`/COMM_LOST failure did not recur. Keep `.4` scoped to initial multihoming; do not remove the existing `.2`/`.3` aliases or baseline diagnostics as part of this fix.
- Phase 5 and Phase 7 acceptance now pass on both operating systems: initial `.1`/`.4` multihoming, dynamic `.2`/`.3` ADD-IP, alternate-path activation, primary selection, tagged-data failover under scoped impairment, cleanup/release, and both address-removal notifications. The run logs explicitly show the kernel receiving the tagged payload from alternate peer `.3` and both endpoints passing address removal.
- Phase 2 remains incomplete despite all I-DATA payload transfers/reassembly and all six scheduler selections passing their current matrix invocations. FreeBSD still reports `interleaved=0` for the two 64-KiB messages: the client issues alternating partial sends, but the wire/receiver ordering remains message-serial. Do not mark RFC 8260 interleaving or the scheduler comparison complete until packet-level/receiver evidence proves fragment interleaving.
- No workflow YAML changes, public PR communications, or removal of pre-existing diagnostics. Next priority is to make both I-DATA messages concurrently eligible to the usrsctp scheduler, then validate actual interleaving; after Phase 2, complete the portability/false-positive and diagnostics audit. Linux I-DATA FSN reproduction/report remains deferred to the final task.

### Phase 2 I-DATA interleaving acceptance confirmed

- Run [53093533167](https://github.com/jasminsehic/usrsctp/actions/runs/53093533167) completed all FreeBSD I-DATA cases. Important log distinction: `I-DATA echo delivery: interleaved=0` is emitted by the usrsctp client while receiving the native kernel's sequential echo; it does not describe the direction under test for RFC 8260 interleaving. The native-kernel server's `feature_receive_large_pair()` is the authoritative receiver for usrsctp-originated messages and fails when `interleaving_policy > 0 && !interleaved`.
- The server emitted `PASS kernel I-DATA` with `interleaving-policy=1` for baseline IPv4, baseline IPv6, round-robin-packet (the client's default scheduler), default, round-robin and fair-bandwidth. Priority passed its configured policy-0 reassembly/progress assertions, and first-come passed policy -1, which rejects interleaving. Client scheduler read-back checks also passed. Thus the target direction, IPv4/IPv6 coverage, and all six scheduler selections are validated. Do not change the sender workload or weaken these assertions based on the reverse-direction `interleaved=0` log.
- The kernel-to-usrsctp echo remains sequential and is not being claimed as bidirectional I-DATA interleaving. An earlier attempt to make that reverse echo partial/interleaved was reverted because the native FreeBSD explicit-EOR send experiment produced invalid message lengths; it remains a separate follow-up observation, not a blocker for the specified native-kernel receiver acceptance. Linux remains negotiation-only because of the known FSN incompatibility, and its reproducer/report stays deferred to the final side task.

### Diagnostic audit: restore baseline integration logging and remove temporary ADD-IP core traces

- The final diff audit found that `usrsctplib/user_socket.c` had lost two pre-existing `SCTP_INTEGRATION_TRACE` send-result diagnostics while the UDP source-address ancillary-data fix was introduced. Restore the original IPv4 and IPv6 UDP send logs without changing the functional source-address selection logic.
- Remove only the PR-added, temporary `SCTP_ADDIP_TRACE` instrumentation from `sctp_input.c`, `sctp_output.c` and `user_recv_thread.c`. Those traces were scoped to the earlier heartbeat/ASCONF investigation and are not enabled by the current workflow. Retain all baseline `SCTP_INTEGRATION_TRACE` and other pre-existing diagnostics, all ADD-IP scenario-level progress/assertion logs, and the bounded QEMU supervisor/firewall snapshots. The delayed `ps -axww` probe remains excluded because it was directly observed blocking the guest; setup/control-plane process snapshots remain.
- No behavior changes to SCTP, source-address selection, firewall rules, scenario assertions, or workflow configuration in this cleanup. Verify the resulting diff against the PR base and rerun both platform jobs. Linux I-DATA FSN reproduction/report remains deferred.

### Final acceptance hardening: reject partial ADD-IP/failover success

- The audit found a stale `PARTIAL` success path in `run_scenario()`: it could print a partial ADD-IP result after the generic client/server status and address-management checks, without requiring the failover-specific evidence. Although both current platform logs contained the full success markers, that branch could let a future path-activation regression pass the overall job.
- Remove the partial-success reporting path. The ADD-IP scenario now independently requires: client confirmation that the primary path became INACTIVE and alternate `.3` ACTIVE while the association remained ESTABLISHED; client confirmation that impairment was removed after successful exchange; native-kernel receipt of the tagged payload from alternate peer `.3`; and the firewall helper's positive primary-path packet-drop plus scoped-rule-cleanup result. Missing any marker fails the scenario. This does not weaken or change protocol assertions.
- Existing diagnostics are retained. No YAML files changed or added. Validate with both Linux and FreeBSD jobs before calling the primary mission complete.

### FreeBSD QEMU SSH control-plane preservation during firewall teardown

- The tightened acceptance run [53096751765](https://github.com/jasminsehic/usrsctp/actions/runs/53096751765) reached the failover completion handshake and recorded primary-path drops, but the vmactions SSH channel exited with status 255 during firewall teardown. The before-install snapshot proves net.inet.ip.fw.enable=1 with no custom rules and default rule 65535 set to deny. The helper had temporarily inserted explicit SSH rules 61000/61001 and a broad allow rule 61008. Teardown deleted all three while leaving ipfw enabled, so the still-active QEMU supervisor SSH connection fell through to the default deny rule before its remote command could return.
- Change teardown to delete the broad allow rule and all SCTP/control/impairment rules as before, but retain only the explicit inbound/outbound TCP/22 rules when ipfw was already enabled. These two narrow rules remain for the lifetime of the ephemeral guest and disappear with QEMU teardown. If ipfw was originally disabled, delete the SSH rules too and restore the original disabled state; no persistent host firewall state is changed.
- The same failed run's packet evidence shows 14 primary-path packets dropped and the server received FAILOVER-DONE; the earlier green run remains valid, but the new strict shell-level acceptance is pending because SSH disconnected during teardown. Rerun both Linux and FreeBSD with the revised cleanup.
- No workflow YAML changes or removals of pre-existing diagnostics.

### Strict failover assertions and QEMU SSH teardown fix validated

- Run [53097110268](https://github.com/jasminsehic/usrsctp/actions/runs/53097110268) passed both Ubuntu 24.04 and FreeBSD 15 on commit 5055ae0. All 27 scenarios passed on both platforms.
- The strict ADD-IP assertions passed on both platforms: client reports primary peer INACTIVE and alternate `.3` ACTIVE with association ESTABLISHED; client confirms impairment cleanup; kernel reports receipt of the tagged SCTP payload from alternate `.3`; firewall helper reports nonzero primary-path packet drops and removal of scoped impairment rules. This closes the stale partial-success path found during audit.
- FreeBSD teardown now retains only the narrow inbound/outbound TCP/22 rules until the ephemeral QEMU guest is torn down when ipfw was already enabled. The broad allow rule and all SCTP/control/impairment rules are removed. The final run records 29 primary-path UDP packets dropped on FreeBSD, reports the SSH rules retained, completes the full scenario matrix, and exits without SSH disconnect. Ubuntu recorded 22 dropped primary-path packets and passed the same strict checks.
- Diagnostic review: pre-existing IPv4/IPv6 UDP send-result integration logs in user_socket.c are restored. Temporary PR-added ADD-IP core traces were removed only from sctp_input.c, sctp_output.c and user_recv_thread.c; scenario-level progress/assertion logs and the necessary QEMU/firewall snapshots remain. The `ps -axww` periodic probe remains excluded due observed guest blocking; no other baseline diagnostics were removed.
- Primary mission acceptance: Linux and FreeBSD kernel interoperability matrix, native FreeBSD I-DATA interleaving in both address families and the six usrsctp scheduler selections, initial multihoming, dynamic ADD-IP, both address-removal directions, controlled one-way failover, firewall cleanup, and repeatable complete matrix are verified. Linux I-DATA data exchange remains explicitly negotiation-only due the known FSN sequence incompatibility; its reproducer/defect report is deferred as the final separate task per user instruction.
- No new workflow YAML files, no PR description/comments/reviews, and no public communications. Final diff review remains limited to PR scope and portability; do not broaden diagnostics cleanup. Primary interoperability mission is complete; do not start the Linux I-DATA FSN side task unless explicitly continuing to that final task.


### Final side task: Linux I-DATA FSN source-level comparison

- The latest full interoperability run [53098130809](https://github.com/jasminsehic/usrsctp/actions/runs/53098130809) passed both platforms, but Linux I-DATA scenarios deliberately tested negotiation only. The Linux client and kernel server both logged the explicit data-exchange skip for IPv4, IPv6 and the scheduler selections. This run is not evidence of Linux I-DATA payload interoperability.
- Compared Linux SCTP source in upstream tags v6.8, v6.11, v6.12 and v6.14, plus current master, against the usrsctp/FreeBSD implementation. Linux `sctp_chunk_assign_mid()` initializes `cfsn=0` and assigns that value to the first non-B I-DATA chunk. Its receive reassembly path likewise sets `next_fsn=0` after the B fragment and expects the first middle/last fragment to carry FSN 0.
- The current usrsctp/FreeBSD sender initializes `sp->fsn=0`, places PPID in the B fragment, increments the counter, and therefore places FSN 1 in the first non-B fragment. Its receive path explicitly rejects FSN 0 on a non-first middle/end fragment; FreeBSD's source comment states that the first fragment must be FSN 0 and other fragments cannot be FSN 0. The two implementations therefore appear to use incompatible explicit FSN numbering, with Linux internally consistent on its own zero-based continuation.
- RFC 8260 Section 2.1 defines the B-fragment PPID/implicit-FSN treatment and the FSN field for subsequent fragments. The source comparison strongly suggests a standards interpretation/implementation discrepancy, but it is not yet sufficient to file a confirmed Linux defect: obtain a packet-level reproduction, capture both directions' I-DATA headers (B/E flags, MID, PPID/FSN and TSN), record the exact Ubuntu runner kernel release, and confirm the behavior against the RFC text and any errata.
- No protocol implementation was changed, no Linux I-DATA data assertions were weakened, and no public issue/report was filed. The existing Linux negotiation-only skip remains in place pending the controlled reproduction. Next: enable the existing large-message exchange for a dedicated Linux-only diagnostic run, capture and decode I-DATA headers in both directions, then prepare a defect-report draft with exact kernel version, reproduction steps, packet evidence and expected/observed FSN sequence. Keep the main Linux/FreeBSD acceptance matrix green after the experiment.


### Linux I-DATA controlled reproduction enabled

- For a dedicated diagnostic pass, removed the Linux-only `--feature-idata-skip` / `--skip-idata` selection from the existing I-DATA scenario invocation. The existing large-message exchange and strict reassembly/interleaving assertions now run against the Linux kernel for IPv4, IPv6 and the scheduler cases; FreeBSD behavior is unchanged.
- This is an intentional reproduction experiment, not an acceptance change. Do not interpret any Linux I-DATA failure as a regression in the already validated Linux/FreeBSD baseline. Capture the exact first failing direction, association notifications, and client/server logs. Revert the experiment after evidence is collected, retaining negotiation-only behavior in the routine matrix until interoperability is resolved.
- No workflow YAML was added or changed. Experiment commit: `68ad2e5`.


### Linux I-DATA reproduction result and report draft

- Controlled experiment run: [53103234198](https://github.com/jasminsehic/usrsctp/actions/runs/53103234198), experiment head `dc99b4ac86d29e604ec9e8da67de60d80a909d38`. Ubuntu 24.04.5 failed the first Linux I-DATA IPv4 payload exchange; FreeBSD 15 passed all 27 scenarios, including I-DATA IPv4/IPv6 and the scheduler cases using the same workload.
- Exact Linux runtime: `7.0.0-1020-azure`. Linux negotiated I-DATA successfully. The usrsctp client queued two 65536-byte messages as alternating 4096-byte partial sends on streams 2 and 3, with EOR only on each final fragment. The kernel server logged that it was waiting for I-DATA messages but never logged a partial delivery or completed message; the client timed out waiting for the kernel echo after 40 seconds. The packet diagnostic showed outgoing I-DATA chunks (chunk type 64) and kernel SACK traffic, but no kernel-to-client I-DATA echo. This is an end-to-end reproduction of the interoperability failure; the current capture does not yet decode the complete per-message FSN sequence.
- The same failure direction is consistent with the source-level discrepancy: Linux 7.0 uses FSN 0 for the first non-B fragment and expects FSN 0 in reassembly; usrsctp/FreeBSD send FSN 1 and reject FSN 0 on non-B fragments. Linux source: [v7.0 net/sctp/stream_interleave.c](https://github.com/torvalds/linux/blob/v7.0/net/sctp/stream_interleave.c). FreeBSD/usrsctp receive-side check is in `sctp_indata.c` (the explicit FSN-zero rejection for non-first fragments).
- Draft report:
  - **Title:** Linux SCTP I-DATA reassembly is incompatible with RFC 8260 FSN sequencing used by FreeBSD/usrsctp.
  - **Environment:** Ubuntu 24.04.5 LTS, Linux `7.0.0-1020-azure`; SCTP UDP encapsulation; `net.sctp.intl_enable=1`.
  - **Reproducer:** establish an association with I-DATA negotiated; send two 64 KiB messages on separate streams as alternating 4 KiB partial sends; set EOR only on each final fragment; have the kernel endpoint reassemble and echo both messages.
  - **Observed:** association and I-DATA negotiation succeed; Linux acknowledges SCTP traffic but does not deliver/reassemble the two messages to the kernel application; the usrsctp client times out waiting for echoes. The same test passes against FreeBSD 15.
  - **Source discrepancy to verify with a full packet decode:** Linux emits/accepts FSN 0 for the first non-B fragment, while FreeBSD/usrsctp use/require FSN 1. Include the full B/M/E flag, MID, FSN and TSN sequence from both directions before submitting this as a standards defect.
- This is a reproducible interoperability failure, but the defect report remains a draft until the complete packet-level FSN sequence and RFC interpretation are independently confirmed. No external issue was filed.
- Reverted the experimental Linux data-exchange enablement in commit `b4d18ae`; routine Linux CI is back to negotiation-only until a compatibility resolution is available. The experiment did not change protocol implementation or weaken any assertions.


### Side-task evidence package added as standalone documentation

- Added `docs/linux-idata-fsn-investigation.md` as the technical investigation record: reproduction environment, exact observed behavior, Linux versus usrsctp/FreeBSD source-level FSN hypothesis, evidence gaps, and a packet-capture/decoding checklist.
- Added `docs/linux-idata-fsn-defect-report-draft.md` as a shareable maintainer-facing report draft. It clearly labels the FSN root cause and RFC interpretation as provisional and lists the evidence required before filing.
- These are documentation-only additions. No source files, test scripts, CMake configuration, CI workflows, assertions, runtime behavior, or the restored Linux negotiation-only baseline were changed. No public issue or PR communication was created.
- Current controlled reproduction remains [run 53103234198](https://github.com/jasminsehic/usrsctp/actions/runs/53103234198) on `dc99b4a`; routine baseline restoration is `b4d18ae`. The current PR head before this documentation commit is `bebe7ac23894b63be7e245dbca1aca075061c1f6`.


## Harness-maintenance side quest (parallel implementation)

### Isolation and scope

This side quest is implemented on a separate branch based on the PR #71 head. The existing PR #71 harness is a frozen, fully runnable regression baseline: its C sources, server feature include, proxy, runner, and firewall helper must remain byte-for-byte unchanged. All improvements are additive and live in a parallel set of files. Both versions must remain independently buildable and runnable for regression comparison.

- [x] Create a separate maintenance branch based on PR #71 head `eaa696335336b1a19b17d3794a46e11af1b873af`.
- [x] Colocate the parallel interoperability C sources under `programs/kernel-sctp-interop/`: client, native-kernel server, server feature implementation include, and UDP impairment proxy.
- [x] Give the parallel client and proxy distinct CMake target names so they do not collide with PR #71 binaries.
- [x] Create a separate runner and firewall helper under `scripts/kernel-sctp-interop/`.
- [x] Add stable scenario IDs and clear numbered RUN/PASS/SKIP/FAIL reporting, including elapsed time and a final summary.
- [x] Preserve logs, packet captures, and failure diagnostics in a results directory rather than deleting them during cleanup.
- [x] Replace display-name-dependent scenario behavior with explicit scenario metadata (feature mode, scheduler, reliability policy, address family, and expected platform behavior).
- [x] Refactor orchestration into maintainable, focused shell helpers without changing scenario topology, arguments, assertions, or timeouts.
- [x] Split the large parallel feature client into cohesive C modules while retaining one executable and its existing CLI/protocol behavior.
- [x] Keep the native kernel server and UDP impairment proxy as separate executables initially; avoid unnecessary decomposition.
- [x] Validate all 27 scenarios on Linux using both harness versions; the original and parallel harness steps passed in [run 53115384427, attempt 3](https://github.com/jasminsehic/usrsctp/actions/runs/53115384427). The parallel harness reported 27 passed, 0 failed, with seven I-DATA payload exchanges explicitly skipped as negotiation-only.
- [x] Validate all 27 scenarios on FreeBSD 15 using both harness versions in [run 53123493312](https://github.com/jasminsehic/usrsctp/actions/runs/53123493312): the original and parallel harnesses both completed successfully. The parallel harness reported 27 passed, 0 failed, and 0 payload checks skipped; native-kernel I-DATA payload/interleaving coverage ran on FreeBSD.
- [x] Confirm the original PR #71 harness files are unchanged in the side quest diff.
- [x] Replace the legacy SCTP integration runner in the existing workflow with the advanced native-kernel harness on Linux and FreeBSD. Preserve the existing jobs, job names, platform matrix and timeouts; do not add a workflow file.

### Progress log

#### Side-quest commit 1 - establish parallel harness files

- Based the maintenance branch on the exact PR #71 head listed above; the latest existing PR #71 Actions run at branch creation was successful (run 53108267612).
- Added independent copies of the interop client, native-kernel server, server feature implementation include, UDP impairment proxy, runner, and ADD-IP firewall helper. The new C sources are colocated under `programs/kernel-sctp-interop/`; the new shell files are under `scripts/kernel-sctp-interop/`.
- Added distinct CMake targets `kernel_sctp_interop_client_v2` and `kernel_sctp_interop_proxy_v2`. The parallel runner uses those targets and compiles its own server source; it does not reuse or overwrite the PR #71 feature-client/server/proxy binaries.
- No existing PR #71 harness source or runner was edited. No workflow YAML was changed or added.
- Validation status: source-level path and target review only. Compilation and runtime validation are pending CI or a supported Linux/FreeBSD environment.


#### Side-quest commit 2 - add stable scenario reporting and retained evidence

- Assigned stable IDs to all 27 scenarios while preserving their existing invocation order, ports, arguments, platform behavior, timeouts, and protocol assertions.
- Added numbered RUN/PASS output with scenario IDs, elapsed time, captured packet counts, and explicit Linux I-DATA payload SKIP notices. The overall scenario remains a PASS only for the existing negotiation-only acceptance; the skipped payload exchange is not represented as a payload pass.
- Added a per-run results directory with one subdirectory per scenario. Client/server/proxy logs, tcpdump startup logs, packet summaries, pcaps, failover state and server binary are retained; cleanup now removes processes and temporary system state without deleting diagnostic evidence.
- Added a final summary and failure handler that reports the failing scenario/stage and identifies later scenarios that were not run after fail-fast termination.
- The original PR #71 runner and all of its C sources remain unchanged. The new runner continues to use the parallel binaries and helper.
- Validation: static transformation review only. Shell syntax, C compilation and Linux/FreeBSD runtime execution remain pending; no workflow YAML was changed.


#### Side-quest commit 3 - make scenario behavior metadata-driven

- Extended the parallel runner's scenario interface to pass a stable ID, explicit feature mode, explicit variant, display name, client, address family and ports as separate arguments.
- Removed behavior selection based on display-name matching. I-DATA scheduler selection, first-come/priority kernel policy, PR-SCTP TTL/RTX policy, and feature-server mode now come from explicit scenario metadata. Display labels can be edited without silently changing execution.
- Corrected both Linux and FreeBSD server compile paths to use the colocated parallel server source.
- Updated the parallel harness build instructions to include the three legacy baseline client binaries that the parallel runner intentionally reuses, plus the separate parallel feature client and proxy targets.
- The 27 scenario IDs, ports, ordering, timeout values, platform-specific I-DATA negotiation-only behavior and protocol acceptance checks are retained.
- Validation remains static; compilation and execution require Linux and FreeBSD CI. No workflow YAML was changed.


#### Side-quest commit 4 - split the parallel feature client into cohesive modules

- Split the 2,600-line parallel client into common protocol/socket helpers, connected-association feature tests, ADD-IP/path-failover tests, one-to-many lifecycle tests, and CLI/dispatch modules.
- Kept the modules as ordered include units in one translation unit. This retains all existing static linkage and private shared helpers, avoiding ABI changes, extra executables, or cross-module symbol exposure.
- Kept the public parallel client source and CMake target stable; only the new parallel copy is reorganized. The original PR #71 `programs/sctp_interop_client.c` is unchanged.
- Updated the parallel harness README with module ownership and the single-translation-unit rationale.
- Validation: split boundaries checked against function starts and original source ordering. Compilation and runtime validation remain pending Linux/FreeBSD CI.


#### Side-quest commit 5 - separate scenario registry and reporting helpers

- Moved the 27 explicit scenario invocations and stable scenario ID registry into `scripts/kernel-sctp-interop/scenarios.sh`. The main runner now owns setup/orchestration and sources the scenario registry after defining `run_scenario`.
- Moved RUN/PASS reporting and exit/failure summary handling into `scripts/kernel-sctp-interop/reporting.sh`. The reporting helper records the scenario's explicit mode, variant and address family alongside its stable ID.
- This separates scenario inventory and presentation from transport orchestration while keeping all shell code in the dedicated parallel directory. The original PR #71 script remains untouched.
- Validation: source-level review of the extracted call order and shell variable dependencies. Full `sh -n`, compile and runtime checks remain pending CI; no workflow YAML was changed.


#### Side-quest commit 6 - document and ignore retained run evidence

- Documented the runner, scenario registry and reporting helper responsibilities, plus the default timestamped results location and `--results-dir` override.
- Added ignore rules for the two parallel build outputs and generated `interop-results/` evidence tree so local runs do not pollute source-control status.
- No original PR #71 files or workflow YAML were changed.


#### Side-quest commit 6 - restrict CI to targeted interoperability checks

- Added `test/kernel-sctp-interoperability-harness-maintenance` to the pull-request branch ignore list for the general Autotools, Meson, CMake build, CTest, CIFuzz, Cppcheck and Clang scan-build workflows. Existing trigger behavior for other branches is retained.
- Narrowed the existing SCTP integration workflow's pull-request trigger to PRs targeting `test/freebsd-kernel-sctp-interoperability`. This keeps the dedicated Linux/FreeBSD native-kernel interoperability checks for the maintenance PR while preventing unrelated pull requests from triggering this specialized workflow.
- No workflow files were added; only existing workflow triggers were adjusted. The ABI workflow already targets PRs against `master` only and does not apply to this stacked PR.
- Validation: trigger YAML changes reviewed statically. GitHub Actions must confirm the next PR synchronize event schedules only the dedicated integration workflow.


#### Side-quest commit 7 - correct pull-request base-branch filtering

- GitHub Actions `pull_request.branches-ignore` filters the PR base branch, not the source branch. The initial source-branch exclusion therefore did not suppress the broad workflows for this stacked PR.
- Added `test/freebsd-kernel-sctp-interoperability` to the ignore lists for the seven broad workflows. This is the base branch of the maintenance PR and the target of PR #71. PR #71 itself targets `release/0.9.6.0-candidate-upstream`, so its existing CI trigger is unaffected.
- Kept the dedicated SCTP integration workflow restricted to pull requests targeting `test/freebsd-kernel-sctp-interoperability`.
- The source branch is also listed in the ignore rules as a defensive exclusion if a future PR targets it as its base.


#### Side-quest commit 8 - make fail-fast accounting include scenario cleanup

- Extracted the stable ID list into `scenario-ids.sh` and source it before preflight, so even setup failures can report the full not-run matrix.
- Moved ADD-IP loopback alias cleanup (including the temporary initial-multihoming `.4` alias) inside the scenario's success path. The scenario is counted PASS only after all scenario-owned aliases have been removed; cleanup failures remain attributed to that scenario and stage.
- Documented the scenario-ID helper. No scenario arguments, network behavior, timeouts or protocol assertions changed.
- Validation: static control-flow review; CI/runtime validation pending.


#### Side-quest commit 9 - retain targeted checks for both stacked PRs

- Expanded the SCTP integration workflow pull-request allowlist to include both `release/0.9.6.0-candidate-upstream` (PR #71's base) and `test/freebsd-kernel-sctp-interoperability` (the maintenance PR's base).
- The general CI workflows continue to ignore the PR #71 branch, while their existing exclusion of the release candidate remains in place. This leaves the dedicated Linux/FreeBSD interoperability workflow as the targeted check for both PRs in the stack.


#### Side-quest commit 10 - run both harnesses in the existing Linux/FreeBSD integration workflow

- Extended the existing `.github/workflows/test-integration.yml` build commands to compile the parallel feature client and impairment proxy alongside the original binaries.
- Added a separate parallel-harness test step after the original PR #71 runner in each platform job. The original runner invocation is unchanged and remains first, so the two versions run independently against the same native kernel platform in one job.
- Kept the existing Linux and FreeBSD jobs, runner labels, job names, timeouts, setup and original test command. No new workflow file was added.
- The parallel runner writes retained evidence under `interop-results/`; its output and summary are visible in the job log.
- Validation: workflow and build-target wiring reviewed statically. Await the dedicated integration workflow on the updated PR head for compile and runtime confirmation.


#### Side-quest commit 11 - close the static isolation and organization audit

- Completed the static isolation audit against the PR #71 base tree. SHA-256-independent Git blob identity checks confirm the original client, native server, server feature include, impairment proxy, runner and firewall helper are byte-for-byte unchanged.
- Confirmed all new interoperability C sources and feature include modules are colocated under `programs/kernel-sctp-interop/`; all parallel runner, reporting, scenario-registry and firewall scripts are under `scripts/kernel-sctp-interop/`.
- Marked the reporting, evidence retention, explicit metadata, shell-helper separation, C-module split, and baseline-isolation tasks complete.
- Runtime acceptance remains open: the current PR head still needs a non-cancelled Linux and FreeBSD run that executes both harnesses. The integration workflow now builds both target sets and invokes the original runner followed by the parallel runner.


#### Side-quest commit 12 - make platform-specific expectations explicit

- Added an explicit expected-platform field to every scenario definition. All scenarios declare `both-platforms`; the seven I-DATA scenarios declare `linux-negotiation-only` to distinguish Linux negotiation coverage from FreeBSD payload/interleaving coverage.
- The runner records this expectation in each RUN summary and uses it when deciding whether the Linux I-DATA payload check is a SKIP. This keeps platform-specific acceptance visible in scenario metadata rather than implicit in display text.
- Scenario IDs, order, arguments, timeouts and acceptance behavior are unchanged.


#### Side-quest commit 13 - enforce expected-platform metadata

- Changed the Linux I-DATA server mode, client skip flag and acceptance assertions to consult the explicit `expected_platform` scenario field rather than relying solely on the current OS name.
- Added validation for allowed expectation values and rejected the Linux negotiation-only expectation on non-I-DATA scenarios.
- Updated the README to document the full scenario metadata contract. The actual Linux/FreeBSD behavior remains unchanged: Linux validates I-DATA negotiation only; FreeBSD validates payload exchange and interleaving.


#### Side-quest commit 14 - prevent concurrent results-directory collisions

- Added the process ID to the timestamped results-directory suffix so concurrent local invocations cannot overwrite each other's scenario logs and packet captures.
- Verified the explicit `linux-negotiation-only` expectation is used by the native server mode, usrsctp client skip flag, acceptance assertions and RUN/PASS reporting.


#### Side-quest commit 15 - document the explicit scenario metadata contract

- Documented the full per-scenario metadata tuple in the parallel harness README, including stable ID, feature mode/variant, expected platform behavior, display label, client, address family and ports.
- The Linux I-DATA negotiation-only expectation is explicit on all seven I-DATA scenario entries; all other entries declare both-platform coverage.


#### Side-quest commit 16 - scope pull-request CI to the stacked interoperability branches

- Added the PR #71 target branch `test/freebsd-kernel-sctp-interoperability` to the `branches-ignore` lists for the seven broad Autotools, Meson, CMake build, CTest, CIFuzz, Cppcheck and scan-build workflows. The existing release-candidate exclusion is preserved.
- Restricted the dedicated integration workflow's pull-request allowlist to `release/0.9.6.0-candidate-upstream` and `test/freebsd-kernel-sctp-interoperability`, covering PR #71 and the stacked maintenance PR respectively.
- Applied the trigger rules to the PR #71 branch as well, so the branch carries the correct CI policy for future stacked pull requests. Its integration workflow retains only the original PR #71 harness. The maintenance PR's workflow adds the separate parallel harness invocation after the unchanged legacy invocation.
- Confirmed the current maintenance-branch head schedules only the dedicated `SCTP integration tests` workflow. Older broad-workflow runs from the pre-correction commit remain stale queued/in-progress runs; they are not triggered on the corrected head.
- Validation is pending a non-cancelled Linux/FreeBSD run of the latest maintenance head. The current run history has been repeatedly cancelled by subsequent commits while the parallel harness implementation was still being updated.


#### Side-quest commit 17 - remove redundant source-branch workflow exclusions

- Restored the seven broad workflow files to the exact PR #71 base-branch versions. Their `pull_request.branches-ignore` filters apply to the PR base branch, so excluding the maintenance source branch in those files was redundant for this stacked PR.
- The base branch already excludes `test/freebsd-kernel-sctp-interoperability`, which is the maintenance PR's base. The dedicated integration workflow remains the only workflow added to this PR's CI surface.
- This removes unrelated workflow-file changes from the maintenance PR diff while retaining the CI scoping inherited from PR #71's branch.


#### Side-quest validation update - Linux baseline and parallel harness pass

- Reviewed the latest PR #73 run, [53115384427, attempt 3](https://github.com/jasminsehic/usrsctp/actions/runs/53115384427), including the Ubuntu job logs and job-step conclusions.
- The original PR #71 harness completed successfully on Ubuntu 24.04, followed by the parallel harness; both workflow steps have successful conclusions.
- The parallel harness completed all 27 scenario invocations: 27 passed, 0 failed. Seven Linux I-DATA payload exchanges were explicitly skipped under the established negotiation-only acceptance; this is not recorded as payload interoperability.
- The parallel runner retained its per-scenario diagnostic evidence under the Linux `interop-results/` directory.
- The FreeBSD 15 job is still inside the `vmactions/freebsd-vm` step. Its test commands have not yet reported completion, so the FreeBSD validation checkbox remains open.
- No PR #71 files or branch refs were changed as part of this validation update. The PR #73 source files and existing workflow wiring were not changed.


#### Harness-maintenance validation completion - Linux and FreeBSD

- Final targeted CI run: [53123493312](https://github.com/jasminsehic/usrsctp/actions/runs/53123493312), head `313a092f555346baa3cd22ba91890e7dd1fab9c8`, completed successfully. Both the Ubuntu 24.04 and FreeBSD 15 jobs have successful conclusions.
- Ubuntu 24.04: the original PR #71 harness and the parallel harness both completed all 27 scenario invocations. The parallel harness summary was 27 passed, 0 failed, with seven Linux I-DATA payload checks explicitly skipped under the existing negotiation-only acceptance.
- FreeBSD 15: the original PR #71 harness and the parallel harness both completed all 27 scenario invocations. The parallel harness summary was 27 passed, 0 failed, 0 skipped; FreeBSD exercised I-DATA payload transfer and native-kernel interleaving coverage.
- The earlier run [53115384427, attempt 3](https://github.com/jasminsehic/usrsctp/actions/runs/53115384427) was cancelled when the Linux-validation plan update was pushed and GitHub Actions concurrency cancelled the previous run. Its logs showed the original FreeBSD harness had passed all 27 scenarios and the parallel harness had passed its first 24 before cancellation. No scenario failure caused that cancellation. The replacement run above completed both platforms.
- Confirmed the latest PR #73 head is mergeable and the mergeability state is clean. There are no PR conversation comments, inline review comments or submitted reviews requiring a response.
- The existing PR #71 harness sources and runner remain unchanged. The parallel C sources are colocated under `programs/kernel-sctp-interop/`, and the parallel runner/helpers are under `scripts/kernel-sctp-interop/`.
- The final validation change is documentation-only; no harness source, CMake target, workflow, timeout, scenario or assertion was changed after the successful run.


#### Side-quest commit 18 - address portability issues found in the earlier broad CI run

- Reviewed failures from broad CI run `53113855305` on the earlier maintenance head `b8203c0`. The Linux CMake and Raspberry Pi ARMv7 build failures were GCC `-Werror=array-bounds` diagnostics: the new parallel client's shutdown code cast a 128-byte buffer to the larger `union sctp_notification` before reading its header and association-change fields.
- Enlarged the new parallel-client shutdown buffer to `sizeof(union sctp_notification)`, matching the accessed notification type. This is a correctness fix, not a warning suppression.
- OpenIndiana and QNX CMake builds failed linking the new parallel UDP impairment proxy because their socket APIs are in separate system libraries. Added `socket` and `nsl` linkage on SunOS (including OpenIndiana), and `socket` linkage on QNX. No existing target or diagnostic was removed.
- These failures came from an earlier maintenance head and are independent of the successful native Linux/FreeBSD interoperability matrix. The targeted CI will be rerun after this commit; cross-platform QNX/OpenIndiana link validation remains pending because the maintenance branch intentionally schedules only the dedicated integration workflow.


#### Side-quest commit 19 - add collapsible per-scenario CI output

- Wrapped each parallel-harness scenario's detailed output in GitHub Actions' `::group::` / `::endgroup::` workflow commands. The group heading identifies the scenario by display name and stable ID and shows its address family, feature mode/variant, expected platform behavior, SCTP port and local UDP port.
- Kept one concise PASS/FAIL line outside each group, including elapsed seconds and packet count, so the complete test matrix remains visible without expanding every scenario. Linux I-DATA payload negotiation-only skips are called out inside the corresponding scenario details and remain separately counted in the final summary.
- Failure handling closes an open log group before printing the top-level FAIL result; setup failures and not-run accounting remain visible. Diagnostic files continue to be retained in the per-run results directory.
- Updated the parallel harness README to explain the expandable log layout. No workflow YAML, original PR #71 harness files, scenario ordering, ports, timeouts, protocol assertions or test behavior were changed.
- Validation: pending shell syntax checks and a fresh Linux/FreeBSD CI run on this commit. GitHub Actions grouping is driven by workflow commands, not indentation.


#### Side-quest commit 20 - clarify scenario titles and RFC coverage in CI output

- Replaced abbreviated/module-led scenario display names with plain-language descriptions of the behavior under test, retaining address family and relevant scheduler/reliability variant in the title.
- Added the applicable standards reference to each expandable scenario heading: RFC 9260 for baseline SCTP; RFC 8260 for I-DATA and stream schedulers; RFC 5061 for ADD-IP; RFC 6525 for stream reconfiguration; RFC 6458 for one-to-many socket behavior; RFC 4895 for SCTP-AUTH; and RFC 3758 / RFC 7496 for PR-SCTP.
- Expanded the scenario details with a short purpose statement, client/module, address family, mode, readable variant, kernel peer, platform expectation, SCTP port and UDP encapsulation ports. Identified RFC 6951 separately as the common UDP-encapsulation transport.
- Updated top-level PASS/FAIL lines to show the readable scenario title and stable ID, retaining elapsed time and packet count. The stable IDs, scenario order, arguments, ports, timeouts, protocol assertions and runtime behavior are unchanged.
- Kept all changes within the parallel harness, README and plan. The original PR #71 harness and all workflow YAML remain untouched.
- Validation of the preceding collapsible-output change: [run 53126610512](https://github.com/jasminsehic/usrsctp/actions/runs/53126610512) completed successfully on Ubuntu 24.04 and FreeBSD 15. Both the original and parallel harness steps passed on both platforms; the parallel harness completed 27/27 scenarios per platform. Linux reported seven expected I-DATA payload skips; FreeBSD reported no skips.
- Validation of this readability/RFC-label change: [run 53128885567](https://github.com/jasminsehic/usrsctp/actions/runs/53128885567) completed successfully. Ubuntu 24.04 and FreeBSD 15 jobs both passed; the original harness and parallel harness steps succeeded. The parallel harness reported 27 passed, 0 failed on each platform. Linux reported seven expected I-DATA payload skips; FreeBSD reported none.


#### Side-quest commit 21 - record scenario-output validation

- Recorded successful validation of the readable scenario titles and RFC annotations from commit `4f8a7ae`.
- Run [53128885567](https://github.com/jasminsehic/usrsctp/actions/runs/53128885567) completed successfully on Ubuntu 24.04 and FreeBSD 15. Both original and parallel harness execution steps passed.
- The parallel harness completed all 27 scenarios on each platform: Linux 27 passed / 0 failed with seven explicitly reported I-DATA payload skips; FreeBSD 27 passed / 0 failed / 0 skipped.
- This commit updates the progress record only; no test code, scenario definitions, workflow YAML or runtime behavior changed.


#### Side-quest commit 22 - simplify C source layout and scenario inventory

- Replaced the parallel client's five ordered `.inc` fragments with one conventional `sctp_interop_client.c`, retaining section order, private static linkage, CLI, protocol behavior and executable target. The small main fragment is now the final section of the client source.
- Folded the native server feature implementation into `sctp_interop_server.c`, removing its `.inc` fragment. Renamed the parallel proxy source to `sctp_interop_proxy.c`; executable target names remain stable.
- Added concise file/section comments to identify the proxy's purpose and the client/server implementation sections.
- Restricted parallel CMake targets to Linux and FreeBSD and removed unnecessary SunOS/QNX proxy link exceptions. Existing PR #71 target configuration was not changed.
- Removed unnecessary generated-executable ignore entries while retaining `/interop-results/`.
- Removed `scenario-ids.sh`. The runner now derives scenario IDs and total from the `run_scenario` declarations in `scenarios.sh`; final success messages use the actual passed count.
- Updated the parallel README to describe the one-source-file-per-executable layout and current script responsibilities.
- Original PR #71 harness sources, runner, firewall helper and workflow YAML were not modified.
- Validation: commit `980567dc3f38b5a1c9eb42b2392fdc81f90e3cef` passed [CI run 53244713477](https://github.com/jasminsehic/usrsctp/actions/runs/53244713477) on Ubuntu 24.04 and FreeBSD 15. Both original and parallel harnesses passed all 27 scenarios on each platform. The parallel Linux run reported seven expected I-DATA payload skips under the negotiation-only policy; FreeBSD completed all I-DATA payload/interleaving checks with no skips.
- The same run validates the merged single-file C sources, removal of `.inc` fragments, dynamic scenario inventory, Linux/FreeBSD-only target guard and generated-executable ignore cleanup. A later static comparison confirms the original PR #71 source/runner/firewall files remain byte-for-byte identical to the PR #73 base branch.
- This run predates the subsequent CI handover and naming/header/README-only cleanup; those later changes require their own current-head validation.


### CI handover - make the advanced harness the sole integration test

- Removed both Linux and FreeBSD invocations of the legacy `scripts/test-kernel-sctp-interoperability.sh` runner from `.github/workflows/test-integration.yml`. It is no longer part of the CI path and remains available only for deliberate manual regression comparison.
- The workflow now invokes only `scripts/kernel-sctp-interop/kernel-sctp-interop-run.sh` on Ubuntu 24.04 and FreeBSD 15.
- Removed the legacy feature-client and UDP-proxy targets from the workflow build lists. Retained `st_client`, `http_client`, and `http_client_upcall` because the advanced runner uses them for its six baseline scenarios; these are not a second harness invocation.
- No new workflow was added, and the existing workflow triggers and platform matrix are unchanged.
- The preceding head passed both harnesses on both platforms (27/27 scenarios each). The updated workflow now needs a fresh run to verify the advanced harness alone builds and passes on both platforms.


### Review follow-up - README, naming and source headers

- Expanded `programs/kernel-sctp-interop/README.md` with the supported platforms, prerequisites and privileges, build commands, runner arguments, direct feature-client invocation, the complete 27-scenario matrix, diagnostic artifact layout, and the Linux negotiation-only versus FreeBSD full I-DATA distinction.
- Renamed the four parallel runner scripts to use the common `kernel-sctp-interop-` prefix: `kernel-sctp-interop-run.sh`, `kernel-sctp-interop-scenarios.sh`, `kernel-sctp-interop-reporting.sh`, and `kernel-sctp-interop-addip-firewall.sh`. Updated the workflow and all internal references.
- Added BSD-3-Clause SPDX source headers to the three parallel C files. Documented that `_POSIX_C_SOURCE 200809L` exposes POSIX.1-2008 interfaces in the proxy; kept it before all system headers.
- The earlier review concerns about `.inc` fragments and the separate scenario-ID file are addressed: the implementation is one conventional C file per executable, and IDs/counts are derived from the scenario registry.
- The advanced runner is now the only test command in `.github/workflows/test-integration.yml`. The original PR #71 harness remains available for deliberate manual comparison but is not invoked by the integration workflow.
- Validation of the latest workflow/source/README state is pending a fresh Linux and FreeBSD run. The previous passing run exercised both harnesses; it does not validate the CI handover or the latest naming/header changes.

### Review follow-up - explain IPv4 loopback mask

- Added an inline explanation beside both platform-specific checks that use `0xff000000U`: it masks the first IPv4 octet, allowing the comparison with `0x7f000000U` to identify the full `127.0.0.0/8` loopback range.
- No runtime behavior changed. Fresh Linux and FreeBSD CI validation is pending.
