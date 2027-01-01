# Linux kernel SCTP I-DATA FSN investigation

**Status:** Reproduced Linux I-DATA data-path failure; exact on-wire FSN sequence and standards conclusion remain unconfirmed.  
**Scope:** Documentation and evidence collection only. This side investigation does not change the validated Linux/FreeBSD interoperability test path.

## Executive summary

The routine PR #71 matrix keeps Linux I-DATA in negotiation-only mode. A separate controlled experiment temporarily enabled the existing large-message I-DATA exchange against the Linux kernel. On Ubuntu 24.04.5 with kernel `7.0.0-1020-azure`, the association negotiated I-DATA, but the Linux kernel endpoint did not deliver the interleaved messages to its application. The usrsctp client timed out waiting for the kernel echo.

The same workload passed against FreeBSD 15. This isolates the observed failure to the Linux-kernel interoperability leg, but does not by itself prove the exact protocol-field cause.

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
- The usrsctp/FreeBSD receive path rejects FSN zero on a non-B fragment; the FreeBSD source documents the first non-B fragment as FSN zero.

Relevant source locations:
- [Linux v7.0 net/sctp/stream_interleave.c](https://github.com/torvalds/linux/blob/v7.0/net/sctp/stream_interleave.c)
- [FreeBSD SCTP input implementation](https://github.com/freebsd/freebsd-src/blob/main/sys/netinet/sctp_indata.c)
- PR branch: `usrsctplib/netinet/sctp_indata.c` and `usrsctplib/netinet/sctp_output.c`

**Interpretation is provisional.** The source suggests a zero-based versus one-based continuation-FSN disagreement, but a source comparison alone is not enough to call this a Linux defect or a violation of RFC 8260. The B-fragment's implicit-FSN semantics, all B/M/E flags, MID, FSN and TSN values must be decoded from a reproducible capture and checked against RFC 8260 and any applicable errata.

## What has been changed in the working test system

The experiment temporarily enabled Linux payload exchange by removing the Linux-only skip selection from the existing I-DATA scenario invocation. After collecting the failure, that experiment was reverted in commit `b4d18aef1c82ee73ec36ba94a1d51dc4ecab1c9a`.

The routine matrix is therefore back to Linux I-DATA negotiation-only. FreeBSD's existing payload/interleaving assertions are unchanged. No SCTP protocol implementation was modified for this side task, no assertions were weakened, and no workflow YAML was added or changed for the experiment.

## Evidence still required

1. Capture a complete run with full packet length and timestamps on the Linux guest's relevant interface, retaining both directions.
2. Decode each I-DATA chunk and record direction, TSN, stream ID, B/M/E flags, MID, PPID (B fragment) and FSN (non-B fragments).
3. Confirm the first non-B fragment's FSN on the wire, and whether the receiver rejects, queues or silently discards it.
4. Capture Linux SCTP notifications and socket-level receive state at the kernel endpoint.
5. Repeat with a minimal single-message fragmented I-DATA workload, then the two-stream interleaved workload. This separates basic fragmentation from interleaving/reassembly.
6. Repeat on a second supported Linux kernel version if practical; record the exact kernel release and distribution for each run.
7. Verify the relevant RFC 8260 text and errata before assigning standards compliance or defect status.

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

**Confirmed:** Linux I-DATA negotiation succeeds, but the tested fragmented/interleaved payload exchange fails against the recorded Linux 7.0 Azure kernel; the same test passes against FreeBSD 15.

**Not yet confirmed:** the precise FSN value transmitted in the failing capture; whether that value alone explains the failure; whether Linux or usrsctp/FreeBSD is inconsistent with RFC 8260; and whether the behavior reproduces on other Linux kernels.

Do not submit a public defect report as a confirmed standards bug until those open points are resolved.


## Standalone reproducer package

A harness-independent implementation has been added under [tools/linux-idata-fsn-repro](../tools/linux-idata-fsn-repro/README.md). It contains a usrsctp client and a native Linux kernel SCTP server, plus a Makefile, launcher and offline pcap decoder.

The launcher runs a single-message 64 KiB fragmentation control and a two-stream 64 KiB interleaving case. Each uses 4 KiB partial sends and final-fragment EOR. It records the exact kernel/distribution and SCTP sysctls, logs association/receive state at both endpoints, captures full-length bidirectional UDP-encapsulated SCTP packets, and produces a timestamped CSV with TSN, stream ID, B/M/E/U flags, MID and PPID/FSN.

The package is source-added but **not yet compiled or run**. It has not produced a new pcap or confirmed any on-wire FSN value. Follow its README to build and run it on the target Linux host. Do not treat its expected timeout as a confirmed FSN root cause; use the generated pcap and independent dissector output to establish the actual sequence.
