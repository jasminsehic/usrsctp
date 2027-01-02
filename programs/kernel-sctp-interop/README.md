# Kernel SCTP interoperability harness

This is the advanced native-kernel interoperability harness used by the repository's SCTP integration workflow. It tests the usrsctp stack as a client against the host operating system's native SCTP implementation on Linux and FreeBSD. The harness is also being used to help confirm an FSN (Fragment Sequence Number) RFC interpretation issue observed in the Linux kernel, in coordination with the Linux SCTP maintainers.

## Coverage

The scenario registry currently contains 27 scenarios:

- Baseline association and data exchange using `st_client`, `http_client`, and `http_client_upcall`, over IPv4 and IPv6.
- Dynamic address reconfiguration (ADD-IP).
- RFC 8260 I-DATA negotiation, payload/interleaving checks and stream-scheduler variants.
- RFC 6525 stream addition and outgoing-stream reset in both directions.
- One-to-many socket operation.
- SCTP-AUTH.
- PR-SCTP timed (TTL) and retransmission-count (RTX) reliability.

Linux I-DATA scenarios are intentionally negotiation-only: the current Linux UDP-encapsulation receive path does not complete the large I-DATA payload exchange. The runner reports those payload checks as skipped, not as payload interoperability. FreeBSD runs the full I-DATA payload, partial-delivery and interleaving assertions.

## Prerequisites

- Linux or FreeBSD with native kernel SCTP support.
- A C compiler, CMake, SCTP development headers/libraries, and the repository's normal build dependencies.
- `tcpdump` for packet capture and verification.
- Root privileges (or equivalent capabilities) because the runner configures SCTP sysctls, loopback aliases and scoped firewall rules, and loads the SCTP module when needed.
- On Linux, the `iproute2` and `iptables` utilities for ADD-IP address setup and failover.
- On FreeBSD, `ifconfig`, `kldload`, `ipfw` and standard SCTP utilities.

The workflow installs the platform-specific dependencies and runs the test with the required privileges.

## Build

From the repository root:

```sh
cmake -S . -B build-kernel-interop -DCMAKE_BUILD_TYPE=Debug \
  -Dsctp_debug=ON -Dsctp_invariants=ON -Dsctp_inet=ON -Dsctp_inet6=ON \
  -Dsctp_build_programs=ON

cmake --build build-kernel-interop --parallel 2 \
  --target st_client http_client http_client_upcall \
  kernel_sctp_interop_client_v2 kernel_sctp_interop_proxy_v2
```

The three baseline clients are existing usrsctp programs exercised by the advanced scenario registry. The feature client and impairment proxy are built from this directory. The native-kernel server is compiled by the runner against the platform SCTP headers and library.

## Run

Run the complete registered scenario matrix from the repository root:

```sh
sudo sh scripts/kernel-sctp-interop/kernel-sctp-interop-run.sh \
  --build-dir build-kernel-interop
```

The runner accepts:

- `--build-dir directory` (required): CMake build directory containing the client executables under `programs/`.
- `--results-dir directory` (optional): parent directory for retained diagnostics. The default is `interop-results/` at the repository root.

There is no per-scenario command-line filter. The runner executes scenarios in the order declared in `scripts/kernel-sctp-interop/kernel-sctp-interop-scenarios.sh`. To change the matrix, edit that registry rather than maintaining a second list of scenario IDs or counts.

The feature client can also be invoked directly for focused debugging. Its positional arguments are the address, SCTP port, local UDP encapsulation port, remote UDP encapsulation port, and one feature-mode selector (for example `--idata-only`, `--reconfig-only`, `--auth-only`, `--pr-sctp-only`, or `--one-to-many-only`). Optional arguments include `--skip-idata` and `--scheduler=0..5`. The runner's scenario registry is the authoritative source for known-good combinations and ports.

## Results and diagnostics

Each run creates a timestamped, platform-specific directory under `interop-results/` (or the supplied results directory). It retains:

- A top-level `summary.txt` with scenario IDs, PASS/FAIL status, elapsed time and packet counts.
- Per-scenario client and native-server logs.
- Packet captures and decoded packet summaries.
- Proxy logs for AUTH and PR-SCTP impairment cases.
- ADD-IP failover/firewall state and diagnostic snapshots when relevant.
- The native server executable compiled for that run.

The runner cleans up processes, temporary loopback aliases and scoped firewall rules while retaining diagnostic evidence. A failed scenario is reported with its stage; scenarios not reached are listed as NOT RUN. GitHub Actions output groups the detailed scenario log and leaves a concise result line visible for each scenario.

## Source files

Each executable has one conventional C source file:

- `sctp_interop_client.c`: the usrsctp feature client, shared protocol helpers and command-line dispatch.
- `sctp_interop_server.c`: the native-kernel SCTP peer and feature-specific server behavior.
- `sctp_interop_proxy.c`: the UDP impairment proxy used by SCTP-AUTH and PR-SCTP tests.

## Runner files

The runner-related scripts share the `kernel-sctp-interop-` prefix:

- `kernel-sctp-interop-run.sh`: platform setup, process orchestration, timeouts and protocol acceptance.
- `kernel-sctp-interop-scenarios.sh`: the ordered scenario registry and its explicit metadata.
- `kernel-sctp-interop-reporting.sh`: collapsible per-scenario logs, PASS/FAIL/SKIP accounting and summary output.
- `kernel-sctp-interop-addip-firewall.sh`: scoped firewall setup, snapshots and cleanup for ADD-IP failover.

Scenario metadata includes a stable ID, feature mode, variant, expected platform behavior, display name, client, address family and ports. Scenario IDs and totals are derived directly from the registry.

## Standards and CI output

The detailed GitHub Actions group identifies the behavior, address family, applicable RFC, client, feature mode, variant, expected platform behavior and SCTP/UDP ports. RFC 6951 is the common UDP-encapsulation transport. Feature coverage includes RFC 9260, RFC 8260, RFC 5061, RFC 6525, RFC 6458, RFC 4895, and RFC 3758 / RFC 7496.
