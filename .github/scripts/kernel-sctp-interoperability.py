#!/usr/bin/env python3
"""Run existing usrsctp clients against native kernel SCTP on Linux or FreeBSD."""

import argparse
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

KERNEL_UDP_PORT = 9899
HTTP_CLIENT_UDP_PORT = 9900
ST_CLIENT_UDP_PORT = 9901


def run(command, *, check=True, timeout=30):
    print("+ " + " ".join(str(part) for part in command), flush=True)
    result = subprocess.run(
        [str(part) for part in command],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        timeout=timeout,
    )
    if result.stdout:
        print(result.stdout, end="" if result.stdout.endswith("\n") else "\n",
              flush=True)
    if check and result.returncode != 0:
        raise RuntimeError("Command exited with status {}".format(result.returncode))
    return result


def configure_kernel():
    if sys.platform.startswith("freebsd"):
        module = run(["kldstat", "-m", "sctp"], check=False)
        if module.returncode != 0:
            loaded = run(["kldload", "sctp"], check=False)
            if loaded.returncode != 0:
                print("SCTP may be built into the kernel; validating its sysctls.",
                      flush=True)

        run(["sysctl", "net.inet.sctp.udp_tunneling_port={}".format(
            KERNEL_UDP_PORT)])
        value = run(["sysctl", "-n", "net.inet.sctp.udp_tunneling_port"])
        if value.stdout.strip() != str(KERNEL_UDP_PORT):
            raise RuntimeError("FreeBSD kernel did not retain UDP encapsulation port 9899.")
        interface = "lo0"
    elif sys.platform.startswith("linux"):
        run(["modprobe", "sctp"], check=False)
        run(["sysctl", "-w", "net.sctp.udp_port={}".format(KERNEL_UDP_PORT)])
        value = run(["sysctl", "-n", "net.sctp.udp_port"])
        if value.stdout.strip() != str(KERNEL_UDP_PORT):
            raise RuntimeError("Linux kernel did not retain UDP encapsulation port 9899.")
        interface = "lo"
    else:
        raise RuntimeError("This test supports Linux and FreeBSD kernels.")

    if shutil.which("tcpdump") is None:
        raise RuntimeError("tcpdump is required to verify UDP encapsulation packets.")
    return interface


def wait_for_server(server, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if server.poll() is not None:
            output = server.stdout.read()
            raise RuntimeError("Kernel SCTP server exited before becoming ready:\n" +
                               output)
        ready, _, _ = select.select([server.stdout], [], [], 0.1)
        if ready:
            line = server.stdout.readline()
            if line:
                print("kernel server: " + line.rstrip(), flush=True)
                if line.startswith("READY "):
                    return
    raise RuntimeError("Timed out waiting for native kernel SCTP server readiness.")


def stop_capture(capture):
    if capture.poll() is None:
        # Let the capture backend deliver packets already queued by loopback.
        time.sleep(1.5)
        capture.send_signal(signal.SIGINT)
    try:
        _, error = capture.communicate(timeout=5)
    except subprocess.TimeoutExpired:
        capture.kill()
        _, error = capture.communicate()
        raise RuntimeError("tcpdump did not stop cleanly.")
    if capture.returncode not in (0, 130):
        raise RuntimeError("tcpdump failed: " + error)
    if error:
        print(error, end="" if error.endswith("\n") else "\n", flush=True)


def verify_capture(pcap_path, local_udp_port, description):
    result = run(["tcpdump", "-nn", "-r", pcap_path], check=False)
    if result.returncode != 0:
        raise RuntimeError("{}: could not read packet capture".format(description))

    lines = [line for line in result.stdout.splitlines()
             if " > " in line and "UDP" in line]
    client_marker = ".{} >".format(local_udp_port)
    kernel_marker = ".{} >".format(KERNEL_UDP_PORT)
    outbound = [line for line in lines if client_marker in line and
                ".{}:".format(KERNEL_UDP_PORT) in line]
    inbound = [line for line in lines if kernel_marker in line and
               ".{}:".format(local_udp_port) in line]
    if not outbound or not inbound:
        raise RuntimeError(
            "{}: capture did not show UDP encapsulated SCTP in both directions "
            "(client-to-kernel={}, kernel-to-client={})".format(
                description, len(outbound), len(inbound)))
    print("PASS: {} captured {} UDP packets in both directions".format(
        description, len(lines)), flush=True)


def run_scenario(server_binary, client_binary, description, family,
                 sctp_port, local_udp_port, client_arguments, capture_directory,
                 interface):
    pcap_path = Path(capture_directory) / (description.replace(" ", "_") + ".pcap")
    capture = subprocess.Popen(
        ["tcpdump", "-U", "-n", "-i", interface, "-w", str(pcap_path),
         "udp", "port", str(KERNEL_UDP_PORT)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )
    server = None
    try:
        time.sleep(0.3)
        if capture.poll() is not None:
            _, error = capture.communicate()
            raise RuntimeError("Could not start tcpdump: " + error)

        server = subprocess.Popen(
            [str(server_binary), family, str(sctp_port), str(local_udp_port)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        wait_for_server(server)

        result = run([client_binary] + client_arguments, check=False, timeout=40)
        if result.returncode != 0:
            raise RuntimeError("{} exited with status {}".format(
                description, result.returncode))
        if description.startswith("st_client"):
            if "Msg of length " not in result.stdout:
                raise RuntimeError("{} did not report receiving SCTP data".format(
                    description))
        elif "native kernel SCTP" not in result.stdout:
            raise RuntimeError("{} did not receive the kernel response body".format(
                description))

        try:
            server_status = server.wait(timeout=12)
        except subprocess.TimeoutExpired:
            server.kill()
            server.wait()
            raise RuntimeError("{}: kernel server did not complete shutdown".format(
                description))
        server_output = server.stdout.read()
        if server_output:
            print(server_output, end="" if server_output.endswith("\n") else "\n",
                  flush=True)
        if server_status != 0:
            raise RuntimeError("{}: kernel server exited with status {}".format(
                description, server_status))

        print("PASS: {}".format(description), flush=True)
    finally:
        if server is not None and server.poll() is None:
            server.terminate()
            try:
                server.wait(timeout=2)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait()
        stop_capture(capture)

    verify_capture(pcap_path, local_udp_port, description)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", required=True)
    args = parser.parse_args()

    build_dir = Path(args.build_dir).resolve()
    programs_dir = build_dir / "programs"
    clients = {
        name: programs_dir / name
        for name in ("st_client", "http_client", "http_client_upcall")
    }
    for name, path in clients.items():
        if not path.is_file():
            raise RuntimeError("Expected built client is missing: {}".format(path))

    interface = configure_kernel()
    server_binary = build_dir / "test_kernel_sctp_server"
    run([
        shutil.which("cc") or "cc",
        "-std=c99", "-Wall", "-Wextra", "-Werror",
        "programs/test_kernel_sctp_server.c",
        "-o", server_binary,
    ])

    with tempfile.TemporaryDirectory(prefix="sctp-kernel-capture-") as captures:
        scenarios = (
            (
                "st_client AF_CONN IPv4",
                clients["st_client"],
                "--ip4", 5101, ST_CLIENT_UDP_PORT,
                ["127.0.0.1", str(ST_CLIENT_UDP_PORT),
                 "127.0.0.1", str(KERNEL_UDP_PORT), "5101"],
            ),
            (
                "http_client IPv4",
                clients["http_client"],
                "--ip4", 5102, HTTP_CLIENT_UDP_PORT,
                ["127.0.0.1", "5102", "0", str(HTTP_CLIENT_UDP_PORT),
                 str(KERNEL_UDP_PORT), "/"],
            ),
            (
                "http_client IPv6",
                clients["http_client"],
                "--ip6", 5103, HTTP_CLIENT_UDP_PORT,
                ["::1", "5103", "0", str(HTTP_CLIENT_UDP_PORT),
                 str(KERNEL_UDP_PORT), "/"],
            ),
            (
                "http_client_upcall IPv4",
                clients["http_client_upcall"],
                "--ip4", 5104, HTTP_CLIENT_UDP_PORT,
                ["127.0.0.1", "5104", "0", str(HTTP_CLIENT_UDP_PORT),
                 str(KERNEL_UDP_PORT), "/"],
            ),
            (
                "http_client_upcall IPv6",
                clients["http_client_upcall"],
                "--ip6", 5105, HTTP_CLIENT_UDP_PORT,
                ["::1", "5105", "0", str(HTTP_CLIENT_UDP_PORT),
                 str(KERNEL_UDP_PORT), "/"],
            ),
        )

        for description, client, family, sctp_port, local_udp_port, argv in scenarios:
            run_scenario(server_binary, client, description, family,
                         sctp_port, local_udp_port, argv, captures, interface)

    print("All three usrsctp clients passed native kernel SCTP interoperability "
          "tests on {}.".format(sys.platform), flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("ERROR: {}".format(error), file=sys.stderr, flush=True)
        sys.exit(1)
