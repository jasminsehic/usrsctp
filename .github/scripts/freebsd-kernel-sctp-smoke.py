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



def check_udp_encapsulation():
    """Verify native kernel SCTP exchanges data using RFC 6951 UDP encapsulation."""
    import tempfile

    udp_port = 9899
    compiler = shutil.which("cc") or shutil.which("clang")
    tcpdump = shutil.which("tcpdump")
    if not compiler or not tcpdump:
        raise RuntimeError("C compiler and tcpdump are required for the UDP encapsulation check.")

    result = run(["sysctl", "net.inet.sctp.udp_tunneling_port={}".format(udp_port)])
    print(result.stdout.strip())

    source = r"""
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/sctp.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int
set_encapsulation(int fd)
{
    struct sctp_udpencaps encapsulation;

    memset(&encapsulation, 0, sizeof(encapsulation));
    encapsulation.sue_address.ss_family = AF_INET;
    ((struct sockaddr_in *)&encapsulation.sue_address)->sin_addr.s_addr =
        htonl(INADDR_LOOPBACK);
    encapsulation.sue_port = htons(9899);
    return (setsockopt(fd, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                       &encapsulation, sizeof(encapsulation)));
}

static int
set_timeout(int fd)
{
    struct timeval timeout;

    timeout.tv_sec = 10;
    timeout.tv_usec = 0;
    return (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
}

int
main(void)
{
    int listener = -1, client = -1, accepted = -1;
    struct sockaddr_in address;
    socklen_t address_length = sizeof(address);
    char buffer[128];
    const char request[] = "kernel-udp-encap-request";
    const char response[] = "kernel-udp-encap-response";
    int result = 1;

    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
    if (listener < 0 || set_timeout(listener) < 0 ||
        set_encapsulation(listener) < 0) {
        perror("create/configure SCTP listener");
        goto out;
    }

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(listener, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(listener, 1) < 0 ||
        getsockname(listener, (struct sockaddr *)&address, &address_length) < 0) {
        perror("bind/listen SCTP listener");
        goto out;
    }

    client = socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
    if (client < 0 || set_timeout(client) < 0 || set_encapsulation(client) < 0) {
        perror("create/configure SCTP client");
        goto out;
    }
    if (connect(client, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("connect over UDP-encapsulated SCTP");
        goto out;
    }

    accepted = accept(listener, NULL, NULL);
    if (accepted < 0 || set_timeout(accepted) < 0) {
        perror("accept SCTP association");
        goto out;
    }

    if (send(client, request, sizeof(request) - 1, 0) != sizeof(request) - 1 ||
        recv(accepted, buffer, sizeof(buffer), 0) != sizeof(request) - 1 ||
        memcmp(buffer, request, sizeof(request) - 1) != 0) {
        perror("client-to-server SCTP data exchange");
        goto out;
    }
    if (send(accepted, response, sizeof(response) - 1, 0) != sizeof(response) - 1 ||
        recv(client, buffer, sizeof(buffer), 0) != sizeof(response) - 1 ||
        memcmp(buffer, response, sizeof(response) - 1) != 0) {
        perror("server-to-client SCTP data exchange");
        goto out;
    }

    puts("Native kernel SCTP bidirectional exchange over UDP encapsulation passed.");
    result = 0;
out:
    if (accepted >= 0) close(accepted);
    if (client >= 0) close(client);
    if (listener >= 0) close(listener);
    return (result);
}
"""

    with tempfile.TemporaryDirectory(prefix="sctp-udp-encap-") as directory:
        source_path = directory + "/udp_encap_check.c"
        binary_path = directory + "/udp_encap_check"
        with open(source_path, "w", encoding="utf-8") as source_file:
            source_file.write(source)

        run([compiler, source_path, "-o", binary_path])
        print("+ {} -nn -i lo0 -c 1".format(tcpdump), flush=True)
        capture = subprocess.Popen(
            [tcpdump, "-nn", "-i", "lo0", "-c", "1"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        try:
            subprocess.run([binary_path], check=True, text=True, timeout=20)
            output, _ = capture.communicate(timeout=10)
            print(output, flush=True)
            if capture.returncode != 0:
                raise RuntimeError("No packet was captured on lo0 during the SCTP exchange.")
            if "UDP" not in output:
                raise RuntimeError("Captured loopback traffic was not UDP-encapsulated SCTP.")
        finally:
            if capture.poll() is None:
                capture.terminate()
                capture.wait(timeout=5)

    print("FreeBSD kernel SCTP UDP encapsulation check passed.", flush=True)

def main():
    if not sys.platform.startswith("freebsd"):
        raise RuntimeError("This test must run inside the FreeBSD VM.")

    load_sctp()
    check_kernel_sysctls()
    check_sctp_headers()
    check_udp_encapsulation()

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
