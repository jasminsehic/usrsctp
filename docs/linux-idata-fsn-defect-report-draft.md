# Draft report: Linux kernel SCTP does not reassemble the tested I-DATA exchange

**Status:** Draft for technical review. Not filed. The exact packet-level FSN sequence and RFC interpretation are still outstanding.

## Summary

An SCTP association between usrsctp and the Linux kernel successfully negotiates I-DATA, but the Linux kernel endpoint does not deliver the tested fragmented/interleaved I-DATA messages to its application. The usrsctp sender times out waiting for the kernel echo. The same test workload passes against FreeBSD 15.

A source-level comparison suggests a possible continuation Fragment Sequence Number (FSN) numbering discrepancy: Linux appears to use/expect FSN 0 for the first non-B fragment, while the corresponding usrsctp/FreeBSD paths use/expect FSN 1. This is a hypothesis pending complete packet decoding and RFC 8260 review, not yet a confirmed standards defect.

## Environment

- Distribution: Ubuntu 24.04.5 LTS
- Kernel: `7.0.0-1020-azure`
- SCTP transport: UDP encapsulation
- Linux SCTP setting: `net.sctp.intl_enable=1`
- Peer implementation: usrsctp client
- Control comparison: FreeBSD 15 native kernel SCTP

## Reproduction

1. Enable Linux kernel SCTP I-DATA support and establish an association with I-DATA successfully negotiated.
2. Send two 65,536-byte user messages on separate streams.
3. Submit the messages as alternating 4,096-byte partial sends so fragments from the two messages are eligible to interleave.
4. Set end-of-record only on each message's final fragment.
5. Have the Linux kernel SCTP endpoint receive/reassemble both messages and echo them to the usrsctp client.

The controlled reproduction was run in [GitHub Actions run 53103234198](https://github.com/jasminsehic/usrsctp/actions/runs/53103234198), using experiment commit `dc99b4ac86d29e604ec9e8da67de60d80a909d38`.

## Expected result

The Linux kernel should reassemble the negotiated I-DATA messages and deliver complete user messages to the receiving application. The application should then echo both messages, allowing the usrsctp client to validate payload lengths and contents.

## Observed result

- Association establishment and I-DATA negotiation succeeded.
- The usrsctp client submitted the two partial-message streams.
- The Linux kernel server remained waiting for I-DATA messages and logged no partial delivery or completed message.
- The client timed out after 40 seconds waiting for the kernel echo.
- The packet diagnostic showed outgoing I-DATA chunks (chunk type 64) and SACK traffic, but no kernel-to-client I-DATA echo.
- FreeBSD 15 passed the same I-DATA workload in the same workflow run.

## Suspected cause: continuation FSN numbering

The Linux source comparison (v6.8, v6.11, v6.12, v6.14 and current master) found `sctp_chunk_assign_mid()` initializing the continuation FSN counter to zero and assigning zero to the first non-B fragment. Its receive reassembly path also initializes the expected FSN to zero after the B fragment.

The corresponding usrsctp/FreeBSD implementation appears to assign one to the first non-B fragment and rejects zero on a non-B fragment.

This may explain why Linux acknowledges transport traffic but does not complete reassembly. However, the experiment's current packet evidence does not yet show a complete per-message FSN sequence. The source-level observation must be verified against an unmodified pcap and the exact RFC 8260 wire semantics before this is presented as the root cause.

## Evidence to attach before filing

- Full pcap containing both directions and the complete fragmented exchange.
- Decoded per-chunk TSN, stream ID, B/M/E flags, MID, B-fragment PPID and non-B FSN.
- Linux kernel release and relevant SCTP sysctl values.
- Exact test command, client/server logs and timeout.
- A corresponding successful FreeBSD 15 capture.
- RFC 8260 section/errata analysis explaining the expected first non-B FSN.

## Questions for maintainers

1. Does the Linux SCTP implementation intentionally define the first non-B I-DATA fragment's FSN as zero?
2. Is that interpretation consistent with RFC 8260's B-fragment implicit-FSN rules and any published errata?
3. If the on-wire sequence is confirmed, should Linux accept the peer's sequence, or is the peer implementation's sequence incorrect?
4. Is there an existing kernel issue or known interoperability note covering this behavior?

## Current disposition

Do not file this as a confirmed Linux standards defect yet. The interoperability failure is reproducible in the recorded environment; the FSN explanation and standards attribution remain provisional.

The experiment was reverted in commit `b4d18aef1c82ee73ec36ba94a1d51dc4ecab1c9a`. Routine PR #71 Linux I-DATA testing remains negotiation-only, while the FreeBSD payload/interleaving coverage and the primary Linux/FreeBSD interoperability matrix remain unchanged.


## Standalone reproducer source

A harness-independent reproducer has been added in the usrsctp repository at `tools/linux-idata-fsn-repro/`. It includes:
- a usrsctp client and native Linux kernel SCTP server;
- a single-message fragmentation control and a two-stream interleaving case;
- a launcher that records kernel identity, logs both endpoints and captures bidirectional UDP-encapsulated SCTP;
- a pcap decoder that emits timestamp, direction, TSN, stream ID, B/M/E/U flags, MID and PPID/FSN fields.

The package has not yet been compiled or executed. No packet capture or exact FSN sequence is available from this standalone version. The report remains a draft until the source builds, the two cases are run, the pcap is decoded and RFC 8260 is checked against the actual on-wire fields.
