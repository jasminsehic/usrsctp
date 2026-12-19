# usrsctp changelog

## 0.9.6.0 release candidate

- Fix address-list allocation, TCB locking, congestion-window calculation, unordered I-DATA accounting, timer handling, AF_CONN heartbeat handling, and abandoned PR-SCTP retransmission ([#757](https://github.com/sctplab/usrsctp/pull/757), [#759](https://github.com/sctplab/usrsctp/pull/759), [#763](https://github.com/sctplab/usrsctp/pull/763), [#769](https://github.com/sctplab/usrsctp/pull/769), [#770](https://github.com/sctplab/usrsctp/pull/770), [#774](https://github.com/sctplab/usrsctp/pull/774), [#775](https://github.com/sctplab/usrsctp/pull/775), [#777](https://github.com/sctplab/usrsctp/pull/777)).
- Fix socket and association lifetime issues, including use-after-free and double-free conditions during close and receive processing ([#772](https://github.com/sctplab/usrsctp/pull/772), [#773](https://github.com/sctplab/usrsctp/pull/773)).
- Defer and serialize receive callbacks to avoid callback races and deadlocks ([commit](https://github.com/jasminsehic/usrsctp/commit/90a0edf5515e99ff1f180a74c4c8192e0c9b0592)).
- Fix stream-reset handling, including ordering of queued reset requests and preservation of unordered DATA during incoming resets ([#778](https://github.com/sctplab/usrsctp/pull/778), [#779](https://github.com/sctplab/usrsctp/issues/779)).
- Fix partial-delivery, receive-queue, timer-start, and synchronous AF_CONN input races ([commit](https://github.com/jasminsehic/usrsctp/commit/d296ec858711ef83e40cc3bba4e69ecd7df330fd)).
- Add regression tests for socket-close races, callback concurrency, partial delivery, stream resets, and address helpers ([commit](https://github.com/jasminsehic/usrsctp/commit/8b13ecc7275ff818223213e751c762d04107ad93)).
- Add a socket-options fuzzer and expand CIFuzz and OSS-Fuzz coverage ([commit](https://github.com/jasminsehic/usrsctp/commit/0b09743dbb98528ecc03a29ade342e409df87d9d)).
- Improve fuzz corpus handling and add automated corpus checks ([commit](https://github.com/jasminsehic/usrsctp/commit/104aec4d4dec1fb31b8afaeaa3fd65c2f554ab0f)).
- Add Solaris, GNU Hurd, QNX 8.0, and Apple SDK build support ([Solaris](https://github.com/jasminsehic/usrsctp/commit/3ebf78c482d822fa8011938b0a9e1fb8c302303c), [GNU Hurd](https://github.com/jasminsehic/usrsctp/commit/1cdbf72e3a7d0ba55a556908c2eea81840426724), [QNX](https://github.com/jasminsehic/usrsctp/commit/bf860c328652fd05de272aaae2f93cf0038da8ed), [Apple](https://github.com/jasminsehic/usrsctp/commit/316e6d5b6e69e16c3a56da5636f66724daf2e522)).
- Expand CI coverage across Linux (including Debian 14 Forky), Windows, macOS, BSD, QNX, Solaris/OpenIndiana, GNU Hurd, and Raspberry Pi OS ARMv7 ([commit](https://github.com/jasminsehic/usrsctp/commit/80f0324f52994e4c11eb5645fafe8341dca07c1f)).
- Consolidate cross-platform builds in GitHub Actions and add ABI compatibility checks against 0.9.5.0 ([commit](https://github.com/jasminsehic/usrsctp/commit/ee5865070d7bacca08ff95e386d92e0a61eb116e)).
- Update the project version and build configuration for 0.9.6.0 ([commit](https://github.com/jasminsehic/usrsctp/commit/e7cb8593b83a54afe53c5033f7d5c1e898806834)).
- Expose SCTP_INTERLEAVING_SUPPORTED in the public header ([commit](https://github.com/jasminsehic/usrsctp/commit/e0e5a02c2e791cda5573c91a81c74055cafe518e)).
- Document platform-dependent sockaddr_conn layout requirements ([commit](https://github.com/jasminsehic/usrsctp/commit/e7cb8593b83a54afe53c5033f7d5c1e898806834)).
- Add QNX support and mbedTLS SHA-1 support ([#654](https://github.com/sctplab/usrsctp/pull/654), [#655](https://github.com/sctplab/usrsctp/pull/655), [#579](https://github.com/sctplab/usrsctp/pull/579)).
- Add SCTP zero-checksum support ([#689](https://github.com/sctplab/usrsctp/pull/689), [#690](https://github.com/sctplab/usrsctp/pull/690)).
- Add CIFuzz integration and update the project manual ([#589](https://github.com/sctplab/usrsctp/pull/589), [#640](https://github.com/sctplab/usrsctp/pull/640), [#694](https://github.com/sctplab/usrsctp/pull/694), [#705](https://github.com/sctplab/usrsctp/pull/705)).
- Fix compatibility with CMake 4, GCC 16, PowerPC macOS, and DragonFlyBSD ([#724](https://github.com/sctplab/usrsctp/pull/724), [#729](https://github.com/sctplab/usrsctp/pull/729), [#733](https://github.com/sctplab/usrsctp/pull/733), [#768](https://github.com/sctplab/usrsctp/pull/768)).

- Unified version and soversion between all supported build systems ([#565](https://github.com/sctplab/usrsctp/pull/565)).
- Simplify ifdefs around pthread typedefs ([#566](https://github.com/sctplab/usrsctp/pull/566)).
- Correct option type for UDP encapsulation port ([#581](https://github.com/sctplab/usrsctp/pull/581)).
- Add mbedtls SHA1 support ([#579](https://github.com/sctplab/usrsctp/pull/579)).
- Unlock TCB whenever returning early from sctp_process_cookie_existing ([#587](https://github.com/sctplab/usrsctp/pull/587)).
- Add support for Apple SDKs missing net/route.h ([#589](https://github.com/sctplab/usrsctp/pull/589)).
- Propagate error cause code to notifications ([#596](https://github.com/sctplab/usrsctp/pull/596)).
- Replace warning flags in Meson with warning_level ([#605](https://github.com/sctplab/usrsctp/pull/605)).
- Change defines to type aliases for better compatibility ([#601](https://github.com/sctplab/usrsctp/pull/601)).
- Fix instances of -Wunusued-but-set-variable ([#604](https://github.com/sctplab/usrsctp/pull/604)).
- Use pthread_rwlock for RW locks in userland ([#639](https://github.com/sctplab/usrsctp/pull/639)).
- Mention OpenBSD support ([#641](https://github.com/sctplab/usrsctp/pull/641)).
- Link usrsctplib against the threads library in CMake ([#644](https://github.com/sctplab/usrsctp/pull/644)).
- Register pthread in usrsctp.pc ([#645](https://github.com/sctplab/usrsctp/pull/645)).
- Add GitHub Actions CIFuzz integration ([#640](https://github.com/sctplab/usrsctp/pull/640)).
- Add support for QNX ([#654](https://github.com/sctplab/usrsctp/pull/654)).
- Fix typos ([#652](https://github.com/sctplab/usrsctp/pull/652)).
- Simplify init_random() to remove QNX special-case ([#655](https://github.com/sctplab/usrsctp/pull/655)).
- Fix nat-state-update for IPv4 ([#658](https://github.com/sctplab/usrsctp/pull/658)).
- Add definition for sctp_ootb_with_zero_cksum ([#689](https://github.com/sctplab/usrsctp/pull/689)).
- Extend use_zero_crc check to AF_CONN sockets ([#690](https://github.com/sctplab/usrsctp/pull/690)).
- Update Manual.md ([#694](https://github.com/sctplab/usrsctp/pull/694)).
- Update Manual.md ([#705](https://github.com/sctplab/usrsctp/pull/705)).
- Separate --enable-debug from --enable-opt in configure ([#700](https://github.com/sctplab/usrsctp/pull/700)).
- Lock ACCEPT_LOCK before checking socket->so_head ([#698](https://github.com/sctplab/usrsctp/pull/698)).
- Add SCTPDBG statements for soref/sorele ([#706](https://github.com/sctplab/usrsctp/pull/706)).
- Enhance timer execution debug log ([#708](https://github.com/sctplab/usrsctp/pull/708)).
- Fix detection of sockaddr_conn.sconn_len when srcdir differs from objdir ([#701](https://github.com/sctplab/usrsctp/pull/701)).
- Fix minimum required version to configure with CMake 4 ([#724](https://github.com/sctplab/usrsctp/pull/724)).
- Fix gcc-16 build error in sctp_usrreq.c ([#729](https://github.com/sctplab/usrsctp/pull/729)).
- Ensure WORDS_BIGENDIAN is defined on powerpc Darwin ([#733](https://github.com/sctplab/usrsctp/pull/733)).
- Fix build with MinGW ([#730](https://github.com/sctplab/usrsctp/pull/730)).
- Fix cmake_minimum_required warning ([#751](https://github.com/sctplab/usrsctp/pull/751)).
- Remove unused variable from SCTP_RESET_STREAMS handling ([#753](https://github.com/sctplab/usrsctp/pull/753)).
- Fix ancillary data alignment on DragonFlyBSD ([#768](https://github.com/sctplab/usrsctp/pull/768)).

The complete upstream comparison is available at:

https://github.com/sctplab/usrsctp/compare/0.9.5.0...master
