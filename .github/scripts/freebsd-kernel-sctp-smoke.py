#!/usr/bin/env python3
"""Smoke-test the native FreeBSD kernel SCTP stack over loopback."""

import shutil
import socket
import subprocess
import sys


# RFC 3758, 4895, 5061, 6525, 4960 and 8260 extension API identifiers.
FEATURE_MACROS = (
    "SCTP_PR_SUPPORTED",
    "SCTP_AUTH_SUPPORTED",
    "SCTP_ASCONF_SUPPORTED",
    "SCTP_RECONFIG_SUPPORTED",
    "SCTP_ECN_SUPPORTED",
    "SCTP_INTERLEAVING_SUPPORTED",
)


def run(command, *, check=True):
    print("+", " ".join(command), flush=True)
    return subprocess.run(command, check=check, text=True,
                          stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT)


def load_sctp():
    status = run(["kldstat", "-m", "sctp"], check=False)
    if status.returncode == 0:
        print("FreeBSD SCTP kernel module is already loaded.")
        return

    loaded = run(["kldload", "sctp"], check=False)
    if loaded.returncode == 0:
        print("Loaded FreeBSD SCTP kernel module.")
    else:
        # SCTP may be compiled into the kernel rather than provided as a
        # module. The socket and sysctl probes below are authoritative.
        print("kldload sctp did not load a module; checking built-in support.")
        print(loaded.stdout)


def check_kernel_sysctls():
    result = run(["sysctl", "-a"], check=False)
    if result.returncode != 0:
        raise RuntimeError("sysctl -a failed: " + result.stdout)
    entries = [line for line in result.stdout.splitlines()
               if line.startswith("net.inet.sctp.")]
    if not entries:
        raise RuntimeError("No net.inet.sctp.* sysctls found; kernel SCTP is unavailable.")
    print("Found FreeBSD SCTP kernel sysctls:")
    for entry in entries[:12]:
        print("  " + entry)
    if len(entries) > 12:
        print("  ... ({} more)".format(len(entries) - 12))


def check_sctp_headers():
    compiler = shutil.which("cc") or shutil.which("clang")
    if not compiler:
        raise RuntimeError("No C compiler found for the FreeBSD SCTP API check.")

    macros = "\n".join(
        "#ifndef {0}\n#error Missing_{0}\n#endif".format(name)
        for name in FEATURE_MACROS
    )
    source = "#include <netinet/sctp.h>\n" + macros + "\nint main(void) { return 0; }\n"
    result = subprocess.run(
        [compiler, "-x", "c", "-fsyntax-only", "-"],
        input=source,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    print("+ {} -x c -fsyntax-only -".format(compiler))
    if result.returncode != 0:
        raise RuntimeError("FreeBSD SCTP header feature check failed:\n" + result.stdout)
    print("FreeBSD SCTP headers expose the expected extension socket-option API:")
    for name in FEATURE_MACROS:
        print("  " + name)


def loopback_exchange(family, socktype, address, label):
    protocol = getattr(socket, "IPPROTO_SCTP", 132)
    server = socket.socket(family, socktype, protocol)
    client = socket.socket(family, socktype, protocol)
    accepted = None
    try:
        server.settimeout(10)
        client.settimeout(10)
        if family == socket.AF_INET6:
            server.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 1)

        server.bind(address)
        server.listen(1)
        destination = server.getsockname()
        print("{}: listening on {}".format(label, destination), flush=True)

        payload = ("kernel-sctp-request:" + label).encode("ascii")
        reply = ("kernel-sctp-reply:" + label).encode("ascii")

        if socktype == socket.SOCK_SEQPACKET:
            # SOCK_SEQPACKET is SCTP's one-to-many socket model. Incoming
            # associations are received on the listening socket; accept()
            # and connected send()/recv() are for SOCK_STREAM sockets.
            sent = client.sendto(payload, destination)
            if sent != len(payload):
                raise RuntimeError("{}: short SCTP send ({}/{})".format(
                    label, sent, len(payload)))
            received, peer = server.recvfrom(4096)
            print("{}: received association data from {}".format(
                label, peer), flush=True)
            if received != payload:
                raise RuntimeError("{}: server received {!r}, expected {!r}".format(
                    label, received, payload))

            sent = server.sendto(reply, peer)
            if sent != len(reply):
                raise RuntimeError("{}: short SCTP reply ({}/{})".format(
                    label, sent, len(reply)))
            received, _ = client.recvfrom(4096)
        else:
            client.connect(destination)
            accepted, peer = server.accept()
            print("{}: accepted association from {}".format(label, peer), flush=True)

            sent = client.send(payload)
            if sent != len(payload):
                raise RuntimeError("{}: short SCTP send ({}/{})".format(
                    label, sent, len(payload)))
            received = accepted.recv(4096)
            if received != payload:
                raise RuntimeError("{}: server received {!r}, expected {!r}".format(
                    label, received, payload))

            sent = accepted.send(reply)
            if sent != len(reply):
                raise RuntimeError("{}: short SCTP reply ({}/{})".format(
                    label, sent, len(reply)))
            received = client.recv(4096)

        if received != reply:
            raise RuntimeError("{}: client received {!r}, expected {!r}".format(
                label, received, reply))

        print("{}: bidirectional SCTP exchange passed".format(label), flush=True)
    finally:
        if accepted is not None:
            accepted.close()
        client.close()
        server.close()


def main():
    if not sys.platform.startswith("freebsd"):
        raise RuntimeError("This test must run inside the FreeBSD VM.")

    load_sctp()
    check_kernel_sysctls()
    check_sctp_headers()

    tests = (
        (socket.AF_INET, socket.SOCK_STREAM, ("127.0.0.1", 0),
         "IPv4 SOCK_STREAM"),
        (socket.AF_INET, socket.SOCK_SEQPACKET, ("127.0.0.1", 0),
         "IPv4 SOCK_SEQPACKET"),
        (socket.AF_INET6, socket.SOCK_STREAM, ("::1", 0, 0, 0),
         "IPv6 SOCK_STREAM"),
        (socket.AF_INET6, socket.SOCK_SEQPACKET, ("::1", 0, 0, 0),
         "IPv6 SOCK_SEQPACKET"),
    )
    for family, socktype, address, label in tests:
        loopback_exchange(family, socktype, address, label)

    print("FreeBSD kernel SCTP smoke test passed.", flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("ERROR: {}".format(error), file=sys.stderr, flush=True)
        sys.exit(1)
