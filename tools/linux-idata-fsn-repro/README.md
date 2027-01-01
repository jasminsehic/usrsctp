# Standalone Linux SCTP I-DATA reproducer

This directory is independent of the PR #71 runner, server executable, CMake targets and test-control protocol. It contains one usrsctp client, one native Linux kernel SCTP server, a launcher and an offline I-DATA header decoder.

The launcher runs two cases against the same Linux kernel:
1. single-message fragmentation: one 65,536-byte message on stream 2, sent as 4,096-byte partial sends;
2. two-stream interleaving: two 65,536-byte messages on streams 2 and 3, submitted as alternating 4,096-byte partial sends.

Both cases first exchange a short progress record. Only the final fragment of each large message carries EOR. The kernel server must reassemble and echo every complete record. This separates a basic fragmented-message failure from the two-stream interleaving failure.

## Requirements

- Linux kernel SCTP support and writable net.sctp.udp_port and net.sctp.intl_enable sysctls.
- C compiler, make, pkg-config, tcpdump, Python 3 and libsctp development headers/library.
- usrsctp development library and headers available through pkg-config package usrsctp.

Build/install libusrsctp separately if needed. From this directory, the following builds and installs the library into a private prefix, then builds the standalone programs:

    sudo apt-get install build-essential cmake pkg-config libsctp-dev tcpdump python3
    cmake -S ../.. -B "$HOME/build-usrsctp" -Dsctp_build_programs=OFF -Dsctp_werror=OFF -DCMAKE_INSTALL_PREFIX="$HOME/.local"
    cmake --build "$HOME/build-usrsctp" --target usrsctp
    cmake --install "$HOME/build-usrsctp"
    export PKG_CONFIG_PATH="$HOME/.local/lib/pkgconfig"
    export LD_LIBRARY_PATH="$HOME/.local/lib"
    pkg-config --modversion usrsctp
    make

The Makefile consumes the installed usrsctp pkg-config file and links the native kernel server with libsctp.

## Run

From this directory:

    make
    sudo ./run-linux.sh ./evidence-$(date -u +%Y%m%dT%H%M%SZ)

The script saves and restores net.sctp.udp_port and net.sctp.intl_enable. It does not change other sysctls, firewall rules, source files or the PR #71 harness. Defaults are SCTP port 9899, kernel UDP encapsulation port 9899 and client UDP port 9900. Override with SCTP_PORT, KERNEL_UDP_PORT and CLIENT_UDP_PORT environment variables if necessary.

## Evidence outputs

The output directory contains environment.txt plus separate single/ and interleaved/ subdirectories. Each case directory contains kernel-server.log, usrsctp-client.log, linux-idata-fsn.pcap, idata-chunks.csv, decoder.log, tcpdump.log and result.txt. The pcap captures both directions on loopback with full packet length. The CSV records packet timestamp, direction, UDP tuple, TSN, stream ID, B/M/E and U flags, MID and the PPID (B fragment) or FSN (non-B fragment) field.

The included decoder supports classic Ethernet or raw-IP pcap with IPv4/IPv6 UDP encapsulation. It does not support pcapng, Linux cooked capture formats, IP fragmentation or IPv6 extension-header chains. Preserve the original pcap and independently inspect it with Wireshark/tshark. For example:

    tshark -r linux-idata-fsn.pcap -d udp.port==9899,sctp -d udp.port==9900,sctp -V > wireshark-decode.txt

Check the actual UDP port mapping and dissector interpretation before relying on decoded field values.

## Interpretation limits

A client timeout and missing kernel echo reproduce the observed application-level failure. They do not prove the suspected FSN mismatch. Verify the first non-B FSN, full TSN/MID/stream sequence and both directions in each pcap; compare against RFC 8260 and applicable errata before attributing fault or standards nonconformance.

The vanilla-kernel captures now confirm a continuation-FSN numbering mismatch. The usrsctp sender emits FSN 1 for the first non-B fragment; Linux v7.4's ordered reassembly path expects FSN 0 after the B fragment. RFC 8260 §2.1 treats the B fragment's FSN as implicitly zero, and FreeBSD/usrsctp use FSN 1 for the first continuation. The standalone reproducer does not alter either SCTP implementation and does not change the routine Linux negotiation-only test in PR #71.


## Vanilla-kernel acceptance requirement

This launcher is a preliminary host-kernel runner, not the final upstream issue reproduction. A distribution kernel, including the GitHub Actions runner's own kernel, does not satisfy the vanilla-kernel acceptance criterion.

The final test must boot an unmodified mainline kernel built from an official kernel.org source release inside a disposable QEMU guest. Run both the native Linux SCTP server and the usrsctp client inside that guest. The guest's `/proc/sys/kernel/tainted` value must be zero before the test starts and remain zero during the reproduction. See [the vanilla-kernel validation plan](../../docs/linux-idata-vanilla-kernel-validation.md).

The standalone sources have been compiled and run inside a disposable QEMU TCG guest booting an unmodified, signature-verified upstream Linux 7.4 kernel. The dedicated PR #72 workflow is the authoritative vanilla-kernel validation; the GitHub runner's host kernel is only the build host. Runs 21, 22 and 25 preserve full evidence artifacts with bidirectional pcaps and independent tshark dissection. Run 25 also preserves the exact output of scripts/get_maintainer.pl for net/sctp/stream_interleave.c. See docs/linux-idata-vanilla-kernel-validation.md for run IDs, artifact IDs, hashes, source metadata and current task status. The single-message failure is reproducible; the interleaved capture confirms cross-stream TSN interleaving but ends before either message's E fragment.
