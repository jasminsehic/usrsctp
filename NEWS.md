usrsctp 0.9.6.0
===============

Release candidate notes
-----------------------

This release candidate combines upstream development since 0.9.5.0 with
additional reliability, concurrency, fuzzing, portability, and CI work.

The release-candidate branch is 96 commits ahead of upstream master at
c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7, with changes across 74 files.
This is a branch comparison, not a count of 96 independent feature changes.

Changes in this release candidate
---------------------------------

Reliability and protocol handling
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Integrates changes originating from upstream sctplab pull requests #757,
  #759, #763, #769, #770, #774, #775, and #777. These cover address-list
  allocation/deallocation, CMT-RPV1 congestion-window division by zero,
  partially delivered unordered I-DATA accounting, iterator initialization,
  timer oversleep accounting, AF_CONN heartbeat addresses, and abandoned
  PR-SCTP retransmission handling. Their inclusion records provenance and
  should not be read as upstream approval or merge status.
- Improves mbuf allocation-failure handling by checking allocation results
  before accessing allocated buffers.
- Fixes receive-queue handling when window-update and socket-buffer waits
  release locks, so the queue entry is reacquired rather than reused after
  the wait.
- Adds protection against a pending SCTP message being retained after an
  association abort.
- Adds regression coverage for concurrent packet input and reads while
  messages are partially delivered, addressing a use-after-free when
  fragments are appended to a message on the receive queue.
- Adapts the T3 retransmission recovery safeguard from upstream PR #780 so
  it does not rely on a send-timer counter that can remain nonzero. PR #780
  is still open upstream at the time of this changelog update.

Userspace callback lifecycle and concurrency
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Adds deferred receive-callback execution so application callbacks are not
  invoked while critical SCTP processing locks are held.
- Serializes queued receive callbacks to avoid concurrent callback execution
  against the same socket.
- Adds socket and association lifetime protection for callbacks that are
  pending or executing, including close and detach paths.
- Improves callback handling during socket close, shutdown, and nested
  callback activity.
- Adds regression programs covering callback reentrancy, receive-callback
  deadlocks, socket-close races, FORWARD-TSN callback races, and synchronous
  AF_CONN conninput reentrancy.

Fuzzing and regression testing
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Adds a socket-options libFuzzer target, dictionary, and dedicated seed
  corpus.
- Improves fragment-fuzzer input handling and adds a fragment dictionary.
- Adds checked-in regression inputs for connection fuzzing.
- Expands AddressSanitizer and ThreadSanitizer coverage and adds repeatable
  concurrency regression tests.
- Adds an OSS-Fuzz build script for the socket-options fuzzer and its seed
  corpus.

Platform support and portability
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Adds Solaris and OpenIndiana build and test coverage.
- Adds QNX 8.0 hosted QEMU build coverage.
- Adds Apple SDK build coverage, including configurations without
  net/route.h.
- Expands validation across Linux, Windows (MSVC, NMake, and MinGW),
  FreeBSD, NetBSD, OpenBSD, DragonFlyBSD, GNU Hurd, QNX, Solaris/OpenIndiana,
  macOS, and Raspberry Pi OS ARMv7.
- Improves platform-specific socket, timer, mbuf, and IPv6 compatibility.

Build, ABI, and CI
~~~~~~~~~~~~~~~~~~

- Updates the library version declarations for 0.9.6.0.
- Expands CMake, Autotools, and Meson build validation. The regression suite
  is registered with CMake; the other build systems are also used for build
  validation.
- Consolidates cross-platform CI and adds hosted platform jobs, timeout
  handling, and focused regression-test execution.
- Adds ABI compatibility checking against the 0.9.5.0 baseline. The check
  compares unoptimized builds to avoid optimization-related ABI-dumper
  differences.
- Adds optional pkg-config metadata installation through Autotools.

Public API and compatibility
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Exposes SCTP_INTERLEAVING_SUPPORTED in the public header so applications
  and fuzz targets can use the public I-DATA interleaving option definition.
- The public struct sockaddr_conn definition is platform-dependent. On QNX
  and GNU Hurd it includes an sconn_len byte, changing the structure layout
  on those platforms. Applications that embed, allocate, serialize, or
  otherwise depend on its binary layout must be rebuilt against matching
  headers and library. Do not treat this structure as having a
  cross-platform wire layout.

Upstream development since 0.9.5.0
---------------------------------

The release candidate is based on upstream master at
c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7, representing 257 upstream commits
since the 0.9.5.0 release. The following is a curated summary of that
upstream development; it is not an exhaustive commit-by-commit list.

Features and protocol support
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Adds QNX operating-system support (#654).
- Adds mbedTLS SHA-1 support (#579).
- Adds SCTP zero-checksum operation, including negotiation, socket
  configuration, and INIT-ACK support.
- Improves IP-level socket options, interface MTU discovery, stream
  scheduling, path-MTU adjustment, and SCTP_MAXSEG handling.
- Documents OpenBSD support (#641).

SCTP protocol correctness and fixes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Improves INIT and INIT-ACK validation, malformed-parameter handling,
  packet validation, and rejection of chunks with invalid lengths.
- Corrects UDP encapsulation port option handling (#581).
- Updates the default initial retransmission timeout to one second in line
  with RFC 4960bis.
- Improves heartbeat timer calculations and prevents integer overflow when
  starting heartbeat timers.
- Improves association restart handling, address-list setup, ECN validation,
  sequence-number initialization, and error-cause propagation (#596).
- Improves ASCONF chunk sizing, IPv4 NAT state updates (#658), stream-reset
  notifications, SHUTDOWN/SHUTDOWN-ACK handling, and graceful peer shutdown.
- Improves read-side socket shutdown, send handling during shutdown, and
  data/notification handling for one-to-one listeners.

Reliability and concurrency
~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Fixes a TCB lock leak in sctp_process_cookie_existing() (#587).
- Switches userspace read/write locks to pthread_rwlock (#639).
- Improves locking in association, socket, and address-management paths,
  including fixes informed by syzkaller.
- Corrects accept-lock handling (#698) and improves remote-address update
  locking.
- Improves timer shutdown and synchronization, socket reference handling,
  and notification delivery.

Build, CI, and portability
~~~~~~~~~~~~~~~~~~~~~~~~~~

- Adds Apple SDK compatibility where net/route.h is unavailable (#589).
- Improves Windows compatibility (#601), Meson warning configuration
  (#605), compiler-warning handling (#604), CMake thread linkage (#644),
  and pthread linkage in pkg-config metadata (#645).
- Adds CIFuzz integration (#640).
- Improves QNX build support (#654, #655).
- Fixes configure-time separation of debug and optimization options (#700),
  sockaddr_conn.sconn_len detection with separate source/object directories
  (#701), CMake 4 configuration (#724), GCC 16 builds (#729), PowerPC
  macOS big-endian detection (#733), MinGW builds (#730), CMake minimum
  version warning configuration (#751), and DragonFlyBSD ancillary-data
  alignment (#768).

Maintenance and documentation
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- Incorporates FreeBSD upstream synchronizations covering socket,
  protocol, memory-management, and portability changes.
- Improves error handling in address and socket-option APIs.
- Improves debug logging for socket references and timer execution
  (#706, #708).
- Updates the project manual (#694, #705).
- Removes unused variables and addresses minor portability and compiler
  issues (#753).

Release-candidate validation status
------------------------------------

This is a release candidate, not a final release. The current branch includes
callback lifecycle and receive-queue concurrency changes with regression
coverage, but validation is not complete:

- The synchronous AF_CONN reentrancy regression must be exercised with
  process-level locking enabled; the default CMake test configuration does
  not by itself establish that coverage.
- Preservation of message boundaries when a receive is interrupted or
  restarted during partial delivery remains a separate outstanding issue.
  The existing partial-delivery race test covers a concurrent receive-queue
  use-after-free, not that message-boundary scenario.
- Final release readiness remains dependent on completion of the
  cross-platform CI matrix and the outstanding regression validation.

