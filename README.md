# usrsctp
[![Coverity Scan Build Status](https://scan.coverity.com/projects/13430/badge.svg)](https://scan.coverity.com/projects/usrsctp)

[![GitHub Actions — Cross-platform CI](../../actions/workflows/build-with-cmake.yml/badge.svg?branch=release%2F0.9.6.0-rc)](../../actions/workflows/build-with-cmake.yml)

This is a userland SCTP stack supporting a range of Unix-like and Windows platforms. The 0.9.6.0 release-candidate CI builds or tests Linux, macOS, Windows, FreeBSD, NetBSD, OpenBSD, DragonFlyBSD, QNX, OpenIndiana, GNU Hurd, Apple SDK targets (iOS, tvOS and watchOS), and Raspberry Pi OS on ARMv7. See [PLATFORMS.md](PLATFORMS.md) for the tested configurations and the distinction between build and runtime coverage.

See the [manual](Manual.md) for API and build information. Release history is in [CHANGELOG.md](CHANGELOG.md), and maintainer release steps are in [RELEASE.md](RELEASE.md).

GitHub Actions is the current continuous-integration system. The [cross-platform workflow](../../actions/workflows/build-with-cmake.yml) and [fuzzing workflow](../../actions/workflows/cifuzz.yml) provide current build and test status.

[Buildbot](http://buildbot.nplab.de:18010/#/console) was the project's previous build system; it is retained here for historical reference.
