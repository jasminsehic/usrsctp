# Linux SCTP I-DATA FSN investigation: report draft

Status: technically substantiated draft; not sent. The plain-text report is in docs/linux-idata-fsn-defect-report.txt.

## Evidence status

- Unmodified official Linux 7.4 kernel.org source was signature-verified, built and booted under QEMU TCG.
- Guest taint was zero before and after testing.
- Native Linux SCTP server and usrsctp client ran inside the guest; I-DATA negotiation succeeded.
- Runs 21, 22 and 25 repeatedly captured the single-message failure. The single-message pcap shows the complete 65,536-byte message with B, continuation FSNs beginning at 1 and E. The Linux server delivered only the progress record.
- The interleaved capture shows actual TSN interleaving across SID 2 and SID 3, but neither stream reaches E before timeout. Do not describe this as a completed two-message reassembly failure.
- tshark independently decoded I-DATA and FSN fields in both captures.
- The Linux 7.4 source sender assigns FSN 0 to the first non-B fragment; its ordered reassembly path expects FSN 0 after B. usrsctp and FreeBSD use FSN 1 for the first continuation. RFC 8260 §2.1 treats B as implicit FSN 0.
- The relevant Linux logic is already present in the initial I-DATA reassembly implementation from 2017-12-08. No recent regression has been identified; a bisect is not currently justified.
- RFC Editor errata search returned no matching RFC 8260 errata. Lore search found adjacent I-DATA receive fixes but no report/fix for this FSN mismatch.

## Maintainer lookup

Run 25 executed scripts/get_maintainer.pl from the exact Linux 7.4 source tree. Its output is preserved in artifact 18399999061, evidence/get-maintainer.txt. Candidate recipients are Marcelo Ricardo Leitner, Xin Long, David S. Miller, Eric Dumazet, Jakub Kicinski, Paolo Abeni, Willem de Bruijn, Simon Horman, linux-sctp@vger.kernel.org and netdev@vger.kernel.org.

## Remaining qualification

The single-message receive failure and the FSN mismatch are strongly supported by the independent wire decode and exact Linux source. A synthetic FSN 0-vs-1 injection test would be useful but is optional to the reproduction acceptance criteria. Keep this draft unfiled until final technical review. No maintainer has been contacted.
