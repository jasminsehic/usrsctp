# Linux kernel SCTP I-DATA FSN investigation

**Status:** Reproduced on an unmodified upstream Linux 7.4 kernel in QEMU TCG. Run 21 independently decoded the complete single-message FSN sequence and confirms the Linux/usrsctp numbering mismatch; final upstream defect disposition and targeted cross-checks remain pending.  
**Scope:** Documentation and evidence collection only. This side investigation does not change the validated Linux/FreeBSD interoperability test path.

## Executive summary

The routine PR #71 matrix keeps Linux I-DATA in negotiation-only mode. A separate controlled experiment temporarily enabled the existing large-message I-DATA exchange against the Linux kernel. On Ubuntu 24.04.5 with kernel `7.0.0-1020-azure`, the association negotiated I-DATA, but the Linux kernel endpoint did not deliver the interleaved messages to its application. The usrsctp client timed out waiting for the kernel echo.

The same workload passed against FreeBSD 15 in the earlier PR #71 experiment. The dedicated PR #72 vanilla-kernel run now provides stronger evidence: the first non-B fragment from usrsctp carries FSN 1, while Linux v7.4's receiver expects FSN 0.

## Reproduction record

- Repository/PR: [jasminsehic/usrsctp PR #71](https://github.com/jasminsehic/usrsctp/pull/71)
- Experiment commit: `dc99b4ac86d29e604ec9e8da67de60d80a909d38`
- Workflow run: [53103234198](https://github.com/jasminsehic/usrsctp/actions/runs/53103234198)
- Linux environment: Ubuntu 24.04.5 LTS; `uname -r`: `7.0.0-1020-azure`
- SCTP setup: UDP encapsulation; Linux `net.sctp.intl_enable=1`; I-DATA negotiation succeeded.
- Workload: two 65,536-byte messages on separate streams, submitted as alternating 4,096-byte partial sends. EOR was applied only to each message's final fragment.
- Observed Linux result: the kernel server waited for I-DATA messages but logged neither partial delivery nor completed message; the client timed out waiting for the kernel echo after 40 seconds.
- Packet-level evidence in that run: outgoing SCTP I-DATA chunks (chunk type 64) and SACK traffic were visible; no kernel-to-client I-DATA echo was observed.
- Control comparison: FreeBSD 15 completed the same I-DATA workload in that run, including its normal feature matrix.

This is an end-to-end reproduction of an interoperability failure. The run's capture did **not** decode every I-DATA header and therefore does not yet establish the exact FSN values transmitted on the wire.

## Source-level hypothesis

The source comparison across Linux v6.8, v6.11, v6.12, v6.14 and current master found the same relevant logic:

- Linux `sctp_chunk_assign_mid()` initializes a local continuation-FSN counter to zero and assigns it to the first non-B I-DATA fragment.
- Linux receive reassembly initializes its expected continuation FSN to zero after the B fragment and accepts the next fragment when its FSN matches that value.
- The corresponding usrsctp/FreeBSD send path initializes its per-message FSN state at zero, advances it before assigning the first non-B fragment, and therefore uses one for that fragment.
- The usrsctp/FreeBSD receive path rejects FSN zero on a non-B fragment. FreeBSD's current input code explicitly states that the first fragment (the B fragment) must be FSN 0 and other middle/end fragments cannot be FSN 0.

Relevant source locations:
- [Linux v7.0 net/sctp/stream_interleave.c](https://github.com/torvalds/linux/blob/v7.0/net/sctp/stream_interleave.c)
- [FreeBSD SCTP input implementation](https://github.com/freebsd/freebsd-src/blob/main/sys/netinet/sctp_indata.c)
- PR branch: `usrsctplib/netinet/sctp_indata.c` and `usrsctplib/netinet/sctp_output.c`

**Interpretation is provisional.** The source suggests a zero-based versus one-based continuation-FSN disagreement, but a source comparison alone is not enough to call this a Linux defect or a violation of RFC 8260. The B-fragment's implicit-FSN semantics, all B/M/E flags, MID, FSN and TSN values must be decoded from a reproducible capture and checked against RFC 8260 and any applicable errata.

## What has been changed in the working test system

The experiment temporarily enabled Linux payload exchange by removing the Linux-only skip selection from the existing I-DATA scenario invocation. After collecting the failure, that experiment was reverted in commit `b4d18aef1c82ee73ec36ba94a1d51dc4ecab1c9a`.

The routine matrix is therefore back to Linux I-DATA negotiation-only. FreeBSD's existing payload/interleaving assertions are unchanged. No SCTP protocol implementation was modified for this side task, no assertions were weakened, and no workflow YAML was added or changed for the experiment.

## Remaining work before final report

1. Optionally add a narrowly scoped FSN boundary cross-check (FSN 0 versus FSN 1) if it can be done without modifying the main usrsctp implementation or changing the validated workload.
2. Preserve runs 21, 22 and 25 and cite their artifact IDs in the final plain-text report.
3. Recheck the RFC Editor errata page and current MAINTAINERS entry immediately before any eventual submission.
4. Keep the report as a draft. Do not contact maintainers or send email.

The required vanilla-kernel reproduction, taint checks, full bidirectional packet capture, independent Wireshark decode and exact-source scripts/get_maintainer.pl invocation are complete. A second kernel version and a synthetic FSN boundary injection would be useful additional coverage but are not required by the current reproduction acceptance criteria.

## Suggested capture and decoding procedure

Run the experiment in an isolated diagnostic environment, not by changing the routine PR matrix. Capture the outer UDP encapsulation and retain the original pcap:

```sh
sudo tcpdump -i any -s 0 -nn -U -w linux-idata-fsn.pcap 'udp port 9899 or udp port 9902'
```

Adjust the filter to the actual local/peer UDP encapsulation ports reported by the test. Preserve the pcap unmodified. Decode the encapsulated SCTP packets with a tool/version that exposes I-DATA fields; if the dissector does not decode FSN/MID, use a small offline decoder and cross-check offsets against the RFC wire format. Do not infer FSN values from packet ordering or from the source code.

For each message, create a table with at least:

| Direction | TSN | Stream | B/M/E | MID | PPID (B only) | FSN (non-B only) |
|---|---:|---:|---|---:|---:|---:|

Retain the packet capture, decoder output, client log, kernel-server log, `uname -a`, `sysctl net.sctp.intl_enable`, and test command together as one evidence bundle.

## Current conclusion

**Confirmed:** the standalone reproducer builds and boots an unmodified official Linux 7.4 kernel in QEMU TCG with guest taint zero before and after. I-DATA negotiation succeeds. Wireshark independently decodes the complete 64 KiB usrsctp-to-Linux message as B followed by FSNs 1..45 and E. The Linux receiver delivers only the progress message and does not complete the large message. The exact Linux v7.4 source starts its ordered reassembly expectation at FSN 0 after B, and the Linux sender also assigns FSN 0 to its first continuation. usrsctp and FreeBSD assign FSN 1 to that continuation and FreeBSD rejects FSN 0 on non-B fragments. RFC 8260 §2.1 treats the B fragment's FSN as implicitly 0; the RFC Editor errata search returned no matching RFC 8260 errata.

**Strongly supported conclusion:** Linux's I-DATA sender and receiver use a continuation-FSN numbering convention that is incompatible with the convention used by usrsctp/FreeBSD and implied by RFC 8260. This explains the reproduced interoperation failure. The interleaved case also confirms actual TSN interleaving across SIDs 2 and 3, but the capture ends before either message's E fragment.

**Still pending before a maintainer-ready defect report:** a narrowly targeted cross-check to isolate FSN 0 versus FSN 1 acceptance, current Lore review completion, scripts/get_maintainer.pl output, and a final review of current mainline source/errata. The FSN counter and ordered reassembly expectation are already present in Linux source history by 2017-12-08, so this does not presently look like a recent regression; a bisect is not justified unless further history review identifies a later introduction.


## Standalone reproducer package

A harness-independent implementation has been added under [tools/linux-idata-fsn-repro](../tools/linux-idata-fsn-repro/README.md). It contains a usrsctp client and a native Linux kernel SCTP server, plus a Makefile, launcher and offline pcap decoder.

The launcher runs a single-message 64 KiB fragmentation control and a two-stream 64 KiB interleaving case. Each uses 4 KiB partial sends and final-fragment EOR. It records the exact kernel/distribution and SCTP sysctls, logs association/receive state at both endpoints, captures full-length bidirectional UDP-encapsulated SCTP packets, and produces a timestamped CSV with TSN, stream ID, B/M/E/U flags, MID and PPID/FSN.

The package has been compiled and executed in the PR #72 CI guest. Run 21 produced complete bidirectional pcaps, repository CSV output and independent tshark dissections for both cases. The single-message capture confirms a B fragment followed by FSNs 1 through 45 and an E fragment. See the current validation plan for run metadata and the retained artifact. The timeout is now correlated with a specific receive-side FSN expectation mismatch, rather than used as the sole basis for the conclusion.


## Revised upstream acceptance gate

The initial Ubuntu runner result was preliminary. The dedicated PR #72 run 21 now meets the vanilla-kernel reproduction and packet-capture requirements: an unmodified official Linux 7.4 kernel was built and signature-verified, booted in a disposable QEMU TCG guest, and tested with the native Linux SCTP server and usrsctp client inside that guest. Guest taint was zero before and after. The complete single-message FSN sequence was independently decoded with tshark. A targeted FSN boundary cross-check and final maintainer-report review remain.

The GitHub Actions runner is only the build host. Its own kernel is not the kernel under test. The QEMU guest evidence must include the exact kernel source version and signature verification, `.config`, `/proc/version`, guest userspace identity, full `dmesg`, SCTP sysctls, `/proc/net/sctp/eps` and `assocs`, endpoint logs, full bidirectional pcap and decoded I-DATA fields. The detailed build/boot/evidence procedure is in [the vanilla-kernel validation plan](linux-idata-vanilla-kernel-validation.md).

The vanilla guest reproduction and independent FSN decode are now complete. Keep the final standards attribution explicitly tied to RFC 8260 §2.1 and the current errata check; do not describe the incomplete interleaved stream as a fully reassembled two-message failure.


## Exact-source maintainer lookup completed

Run 25 executed the Linux 7.4 source tree's own scripts/get_maintainer.pl against net/sctp/stream_interleave.c. The output is preserved in artifact 18399999061 at evidence/get-maintainer.txt:

- Marcelo Ricardo Leitner <marcelo.leitner@gmail.com> (maintainer:SCTP PROTOCOL)
- Xin Long <lucien.xin@gmail.com> (maintainer:SCTP PROTOCOL)
- David S. Miller <davem@davemloft.net> (maintainer:NETWORKING [GENERAL])
- Eric Dumazet <edumazet@kernel.org> (maintainer:NETWORKING [GENERAL])
- Jakub Kicinski <kuba@kernel.org> (maintainer:NETWORKING [GENERAL])
- Paolo Abeni <pabeni@redhat.com> (maintainer:NETWORKING [GENERAL])
- Willem de Bruijn <willemb@google.com> (maintainer:NETWORKING [GENERAL])
- Simon Horman <horms@kernel.org> (reviewer:NETWORKING [GENERAL])
- linux-sctp@vger.kernel.org (open list:SCTP PROTOCOL)
- netdev@vger.kernel.org (open list:NETWORKING [GENERAL])

No contact has been made. These are candidate recipients only.
