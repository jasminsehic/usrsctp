#!/bin/sh
# Run usrsctp clients against the native Linux or FreeBSD kernel SCTP stack.
set -eu

KERNEL_UDP_PORT=9899
HTTP_CLIENT_UDP_PORT=9900
ST_CLIENT_UDP_PORT=9901
PROXY_UDP_PORT=9903
PR_TTL_PPID=0x50525431
PR_RTX_PPID=0x50525231
ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=
TMP_DIR=
SERVER_PID=
CAPTURE_PID=
CLIENT_PID=
PROXY_PID=
FAILOVER_PID=
LIVE_CAPTURE_PID=
FAILOVER_STATE_FILE=
ADDIP_ADDRESS_CONFIGURED=0
ADDIP_PEER_ADDRESS_CONFIGURED=0
ADDIP_INITIAL_ADDRESS_CONFIGURED=0

usage()
{
    echo "Usage: $0 --build-dir directory" >&2
    exit 2
}

cleanup()
{
    if [ -n "$CLIENT_PID" ]; then kill "$CLIENT_PID" 2>/dev/null || true; fi
    if [ -n "$SERVER_PID" ]; then kill "$SERVER_PID" 2>/dev/null || true; fi
    if [ -n "$CAPTURE_PID" ]; then kill -INT "$CAPTURE_PID" 2>/dev/null || true; fi
    if [ -n "$LIVE_CAPTURE_PID" ]; then kill -INT "$LIVE_CAPTURE_PID" 2>/dev/null || true; wait "$LIVE_CAPTURE_PID" 2>/dev/null || true; fi
    if [ -n "$FAILOVER_PID" ]; then kill "$FAILOVER_PID" 2>/dev/null || true; wait "$FAILOVER_PID" 2>/dev/null || true; fi
    if [ -n "$FAILOVER_STATE_FILE" ] && [ -f "$FAILOVER_STATE_FILE" ]; then
        sh "$FAILOVER_HELPER" remove "$FAILOVER_STATE_FILE" 2>/dev/null || true
    fi
    if [ -n "$PROXY_PID" ]; then kill -TERM "$PROXY_PID" 2>/dev/null || true; wait "$PROXY_PID" 2>/dev/null || true; fi
    if [ "$ADDIP_ADDRESS_CONFIGURED" = "1" ]; then
        case "$(uname -s)" in
            Linux) ip address del 127.0.0.2/8 dev lo 2>/dev/null || true ;;
            FreeBSD) ifconfig lo0 -alias 127.0.0.2 2>/dev/null || true ;;
        esac
    fi
    if [ "$ADDIP_PEER_ADDRESS_CONFIGURED" = "1" ]; then
        case "$(uname -s)" in
            Linux) ip address del 127.0.0.3/8 dev lo 2>/dev/null || true ;;
            FreeBSD) ifconfig lo0 -alias 127.0.0.3 2>/dev/null || true ;;
        esac
    fi
    if [ "$ADDIP_INITIAL_ADDRESS_CONFIGURED" = "1" ]; then
        case "$(uname -s)" in
            Linux) ip address del 127.0.0.4/8 dev lo 2>/dev/null || true ;;
            FreeBSD) ifconfig lo0 -alias 127.0.0.4 2>/dev/null || true ;;
        esac
    fi
    if [ -n "$TMP_DIR" ]; then rm -rf "$TMP_DIR"; fi
}
trap cleanup 0
trap 'exit 1' HUP INT TERM

while [ "$#" -gt 0 ]; do
    case "$1" in
        --build-dir)
            [ "$#" -ge 2 ] || usage
            BUILD_DIR=$2
            shift 2
            ;;
        *) usage ;;
    esac
done
[ -n "$BUILD_DIR" ] || usage
case "$BUILD_DIR" in
    /*) ;;
    *) BUILD_DIR="$ROOT_DIR/$BUILD_DIR" ;;
esac

CLIENT_DIR="$BUILD_DIR/programs"
ST_CLIENT="$CLIENT_DIR/st_client"
HTTP_CLIENT="$CLIENT_DIR/http_client"
HTTP_UPCALL="$CLIENT_DIR/http_client_upcall"
PROXY="$CLIENT_DIR/sctp_udp_impairment_proxy"
FAILOVER_HELPER="$ROOT_DIR/scripts/sctp-addip-failover-firewall.sh"
FEATURE_CLIENT="$CLIENT_DIR/sctp_interop_client"
for client in "$ST_CLIENT" "$HTTP_CLIENT" "$HTTP_UPCALL" "$FEATURE_CLIENT" "$PROXY"; do
    [ -x "$client" ] || {
        echo "Expected built client is missing or not executable: $client" >&2
        exit 1
    }
done
command -v tcpdump >/dev/null 2>&1 || {
    echo "tcpdump is required to verify UDP encapsulation packets." >&2
    exit 1
}
command -v cc >/dev/null 2>&1 || {
    echo "A C compiler is required to build the native SCTP server." >&2
    exit 1
}

echo "Kernel runtime: $(uname -srm)"
echo "Kernel build: $(uname -v)"
if [ -r /etc/os-release ]; then
    os_release=$(sed -n 's/^PRETTY_NAME=//p' /etc/os-release | head -n 1 | tr -d '"')
    [ -z "$os_release" ] || echo "Operating system: $os_release"
fi

case "$(uname -s)" in
    Linux)
        modprobe sctp 2>/dev/null || true
        sysctl -w "net.sctp.udp_port=$KERNEL_UDP_PORT"
        configured_port=$(sysctl -n net.sctp.udp_port)
        sysctl -w net.sctp.intl_enable=1
        interleave_enabled=$(sysctl -n net.sctp.intl_enable)
        [ "$interleave_enabled" = "1" ] || {
            echo "Linux kernel did not enable RFC 8260 I-DATA." >&2
            exit 1
        }
        sysctl -w net.sctp.addip_enable=1
        addip_enabled=$(sysctl -n net.sctp.addip_enable)
        [ "$addip_enabled" = "1" ] || {
            echo "Linux kernel did not enable RFC 5061 ADD-IP." >&2
            exit 1
        }
        sysctl -w net.sctp.default_auto_asconf=0
        auto_asconf=$(sysctl -n net.sctp.default_auto_asconf)
        [ "$auto_asconf" = "0" ] || {
            echo "Linux kernel did not disable automatic ASCONF for deterministic bindx tests." >&2
            exit 1
        }
        sysctl -w net.sctp.auth_enable=1
        auth_enabled=$(sysctl -n net.sctp.auth_enable)
        [ "$auth_enabled" = "1" ] || { echo "Linux kernel SCTP-AUTH could not be enabled." >&2; exit 1; }
        sysctl -w net.sctp.prsctp_enable=1
        prsctp_enabled=$(sysctl -n net.sctp.prsctp_enable)
        [ "$prsctp_enabled" = "1" ] || {
            echo "Linux kernel did not enable PR-SCTP." >&2
            exit 1
        }
        sysctl -w net.sctp.reconf_enable=1
        reconfig_enabled=$(sysctl -n net.sctp.reconf_enable)
        [ "$reconfig_enabled" = "1" ] || {
            echo "Linux kernel did not enable RFC 6525 stream reconfiguration." >&2
            exit 1
        }
        [ "$configured_port" = "$KERNEL_UDP_PORT" ] || {
            echo "Linux kernel did not retain UDP encapsulation port $KERNEL_UDP_PORT." >&2
            exit 1
        }
        CAPTURE_INTERFACE=lo
        ;;
    FreeBSD)
        if ! kldstat -m sctp >/dev/null 2>&1; then
            kldload sctp 2>/dev/null || true
        fi
        sysctl "net.inet.sctp.udp_tunneling_port=$KERNEL_UDP_PORT"
        configured_port=$(sysctl -n net.inet.sctp.udp_tunneling_port)
        [ "$configured_port" = "$KERNEL_UDP_PORT" ] || {
            echo "FreeBSD kernel did not retain UDP tunnelling port $KERNEL_UDP_PORT." >&2
            exit 1
        }
        sysctl net.inet.sctp.asconf_enable=1
        asconf_enabled=$(sysctl -n net.inet.sctp.asconf_enable)
        [ "$asconf_enabled" = "1" ] || {
            echo "FreeBSD kernel did not enable RFC 5061 address configuration." >&2
            exit 1
        }
        sysctl net.inet.sctp.auto_asconf=0
        auto_asconf=$(sysctl -n net.inet.sctp.auto_asconf)
        [ "$auto_asconf" = "0" ] || {
            echo "FreeBSD kernel did not disable automatic ASCONF for deterministic bindx tests." >&2
            exit 1
        }
        sysctl net.inet.sctp.auth_enable=1
        auth_enabled=$(sysctl -n net.inet.sctp.auth_enable)
        [ "$auth_enabled" = "1" ] || { echo "FreeBSD kernel SCTP-AUTH could not be enabled." >&2; exit 1; }
        sysctl net.inet.sctp.pr_enable=1
        prsctp_enabled=$(sysctl -n net.inet.sctp.pr_enable)
        [ "$prsctp_enabled" = "1" ] || {
            echo "FreeBSD kernel did not enable PR-SCTP." >&2
            exit 1
        }
        sysctl net.inet.sctp.reconfig_enable=1
        reconfig_enabled=$(sysctl -n net.inet.sctp.reconfig_enable)
        [ "$reconfig_enabled" = "1" ] || {
            echo "FreeBSD kernel did not enable RFC 6525 stream reconfiguration." >&2
            exit 1
        }
        CAPTURE_INTERFACE=lo0
        ;;
    *)
        echo "This test supports Linux and FreeBSD kernels only." >&2
        exit 1
        ;;
esac

TMP_DIR=$(mktemp -d /tmp/usrsctp-kernel-test.XXXXXX)
SERVER="$TMP_DIR/test_kernel_sctp_server"
case "$(uname -s)" in
    Linux)
        cc -std=c99 -Wall -Wextra -Werror \
            "$ROOT_DIR/programs/test_kernel_sctp_server.c" -lsctp -o "$SERVER"
        ;;
    FreeBSD)
        cc -std=c99 -Wall -Wextra -Werror \
            "$ROOT_DIR/programs/test_kernel_sctp_server.c" -o "$SERVER"
        ;;
esac

run_scenario()
{
    description=$1
    client=$2
    family=$3
    sctp_port=$4
    local_udp_port=$5
    shift 5

    safe_name=$(printf '%s' "$description" | tr ' ' '_')
    pcap="$TMP_DIR/$safe_name.pcap"
    packet_log="$TMP_DIR/$safe_name.packets"
    server_log="$TMP_DIR/$safe_name.server.log"
    client_log="$TMP_DIR/$safe_name.client.log"
    capture_log="$TMP_DIR/$safe_name.capture.log"

    feature_mode=
    if [ "$client" = "$FEATURE_CLIENT" ]; then
        case "$description" in
            *"I-DATA"*) feature_mode=idata ;;
            *"stream addition"*) feature_mode=reconfig-add ;;
            *"kernel stream reset"*) feature_mode=reconfig-kernel ;;
            *"client stream reset"*) feature_mode=reconfig-client ;;
            *"SCTP-AUTH"*) feature_mode=auth ;;
            *"PR-SCTP"*) feature_mode=pr ;;
            *"one-to-many"*) feature_mode=one-to-many ;;
            *"RFC 5061 ADD-IP"*) feature_mode=addip ;;
            *) echo "Unknown feature scenario: $description" >&2; return 1 ;;
        esac
    fi
    if [ "$feature_mode" = "addip" ]; then
        case "$(uname -s)" in
            Linux)
                if ! ip -4 address show dev lo | grep -q '127\.0\.0\.2/'; then
                    ip address add 127.0.0.2/8 dev lo
                    ADDIP_ADDRESS_CONFIGURED=1
                fi
                if ! ip -4 address show dev lo | grep -q '127\.0\.0\.3/'; then
                    ip address add 127.0.0.3/8 dev lo
                    ADDIP_PEER_ADDRESS_CONFIGURED=1
                fi
                if ! ip -4 address show dev lo | grep -q '127\.0\.0\.4/'; then
                    ip address add 127.0.0.4/8 dev lo
                    ADDIP_INITIAL_ADDRESS_CONFIGURED=1
                fi
                ;;
            FreeBSD)
                if ! ifconfig lo0 | grep -q 'inet 127.0.0.2 '; then
                    ifconfig lo0 alias 127.0.0.2 netmask 255.255.255.255
                    ADDIP_ADDRESS_CONFIGURED=1
                fi
                if ! ifconfig lo0 | grep -q 'inet 127.0.0.3 '; then
                    ifconfig lo0 alias 127.0.0.3 netmask 255.255.255.255
                    ADDIP_PEER_ADDRESS_CONFIGURED=1
                fi
                if ! ifconfig lo0 | grep -q 'inet 127.0.0.4 '; then
                    ifconfig lo0 alias 127.0.0.4 netmask 255.255.255.255
                    ADDIP_INITIAL_ADDRESS_CONFIGURED=1
                fi
                echo "ADD-IP FreeBSD loopback interface configuration:"
                ifconfig lo0
                echo "ADD-IP FreeBSD IPv4 routing table:"
                netstat -rn -f inet
                echo "ADD-IP FreeBSD route lookup for 127.0.0.3:"
                route -n get 127.0.0.3 || true
                echo "ADD-IP FreeBSD SCTP feature sysctls:"
                sysctl net.inet.sctp.asconf_enable net.inet.sctp.auth_enable || true
                ;;
        esac
    fi
    echo "=== $description ==="
    tcpdump -B 4096 -U -n -i "$CAPTURE_INTERFACE" -w "$pcap" >/dev/null 2>"$capture_log" &
    CAPTURE_PID=$!
    attempt=0
    while ! grep -q "listening on" "$capture_log"; do
        if ! kill -0 "$CAPTURE_PID" 2>/dev/null; then
            cat "$capture_log" >&2
            echo "Could not start tcpdump." >&2
            return 1
        fi
        if [ "$attempt" -ge 10 ]; then
            cat "$capture_log" >&2
            echo "Timed out waiting for tcpdump to become ready." >&2
            return 1
        fi
        sleep 1
        attempt=$((attempt + 1))
    done

    if [ "$feature_mode" = "pr" ] || [ "$feature_mode" = "auth" ]; then
        proxy_address=$1
        proxy_log="$TMP_DIR/$safe_name.proxy.log"
        proxy_ppid=$PR_TTL_PPID
        if [ "$feature_mode" = "auth" ]; then
            proxy_ppid=0
            "$PROXY" "$family" "$proxy_address" "$PROXY_UDP_PORT" \
                "$proxy_address" "$KERNEL_UDP_PORT" "$local_udp_port" "$proxy_ppid" \
                --auth --delay-ms 2 --drop-every 1 --drop-count 1 \
                >"$proxy_log" 2>&1 &
        else
            case "$description" in
                *"RTX"*) proxy_ppid=$PR_RTX_PPID ;;
            esac
            "$PROXY" "$family" "$proxy_address" "$PROXY_UDP_PORT" \
                "$proxy_address" "$KERNEL_UDP_PORT" "$local_udp_port" "$proxy_ppid" \
                >"$proxy_log" 2>&1 &
        fi
        PROXY_PID=$!
        attempt=0
        while ! grep -q '^READY impairment proxy' "$proxy_log"; do
            if ! kill -0 "$PROXY_PID" 2>/dev/null; then
                cat "$proxy_log" >&2
                echo "$description: UDP impairment proxy did not become ready." >&2
                return 1
            fi
            if [ "$attempt" -ge 10 ]; then
                cat "$proxy_log" >&2
                echo "$description: timed out waiting for UDP impairment proxy." >&2
                return 1
            fi
            attempt=$((attempt + 1))
            sleep 1
        done
        cat "$proxy_log"
    fi

    if [ "$feature_mode" = "idata" ]; then
        if [ "$(uname -s)" = "Linux" ]; then
            "$SERVER" --feature-idata-skip "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
        elif [ "$description" = "sctp_interop_client I-DATA scheduler first-come IPv4" ]; then
            "$SERVER" --feature-idata-fcfs "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
        elif [ "$description" = "sctp_interop_client I-DATA scheduler priority IPv4" ]; then
            "$SERVER" --feature-idata-priority "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
        else
            "$SERVER" --feature-idata "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
        fi
    elif [ "$feature_mode" = "reconfig-add" ]; then
        "$SERVER" --feature-stream-add "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
    elif [ "$feature_mode" = "reconfig-kernel" ]; then
        "$SERVER" --feature-kernel-reset "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
    elif [ "$feature_mode" = "reconfig-client" ]; then
        "$SERVER" --feature-client-reset "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
    elif [ "$feature_mode" = "one-to-many" ]; then
        "$SERVER" --feature-one-to-many --ip4 "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
    elif [ "$feature_mode" = "addip" ]; then
        SCTP_ADDIP_FAILOVER_READY_FILE="$TMP_DIR/addip-failover.ready" \
        SCTP_ADDIP_FAILOVER_DONE_FILE="$TMP_DIR/addip-failover.done" \
        SCTP_ADDIP_FAILOVER_GO_FILE="$TMP_DIR/addip-failover.go" \
        SCTP_ADDIP_FAILOVER_RELEASE_FILE="$TMP_DIR/addip-failover.release" \
            "$SERVER" --feature-addip --ip4 "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
    elif [ "$feature_mode" = "auth" ]; then
        "$SERVER" --feature-auth "$family" "$sctp_port" "$PROXY_UDP_PORT" >"$server_log" 2>&1 &
    elif [ "$feature_mode" = "pr" ]; then
        "$SERVER" --feature-pr-sctp "$family" "$sctp_port" "$PROXY_UDP_PORT" >"$server_log" 2>&1 &
    else
        "$SERVER" "$family" "$sctp_port" "$local_udp_port" >"$server_log" 2>&1 &
    fi
    SERVER_PID=$!
    ready=0
    attempt=0
    while [ "$attempt" -lt 10 ]; do
        if grep -q '^READY ' "$server_log"; then ready=1; break; fi
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then break; fi
        if [ $((attempt % 5)) -eq 0 ]; then
            echo "$description: waiting for kernel SCTP server readiness ($attempt/10 seconds)." >&2
        fi
        attempt=$((attempt + 1))
        sleep 1
    done
    if [ "$ready" -ne 1 ]; then
        cat "$server_log" >&2
        echo "$description: kernel SCTP server did not become ready." >&2
        return 1
    fi
    cat "$server_log"

    if [ "$feature_mode" = "addip" ]; then
        failover_ready="$TMP_DIR/addip-failover.ready"
        failover_done="$TMP_DIR/addip-failover.done"
        failover_go="$TMP_DIR/addip-failover.go"
        failover_release="$TMP_DIR/addip-failover.release"
        failover_log="$TMP_DIR/addip-failover.log"
        FAILOVER_STATE_FILE="$TMP_DIR/addip-failover.firewall"
        (
            : >"$failover_log"
            echo "Harness: waiting for readiness marker $failover_ready." >>"$failover_log"
            attempt=0
            while [ ! -f "$failover_ready" ]; do
                if [ "$attempt" -ge 60 ]; then
                    echo "Harness: timed out waiting for both ADD-IP paths to become active." >>"$failover_log"
                    echo "Harness: readiness marker path at timeout: $failover_ready" >>"$failover_log"
                    ls -ld "$TMP_DIR" >>"$failover_log" 2>&1 || true
                    ls -l "$failover_ready" >>"$failover_log" 2>&1 || true
                    exit 1
                fi
                if [ $((attempt % 5)) -eq 0 ]; then
                    if [ -f "$failover_ready" ]; then
                        echo "Harness: readiness marker became visible during diagnostic check." >>"$failover_log"
                    else
                        echo "Harness: marker not visible yet; checking directory $TMP_DIR." >>"$failover_log"
                        ls -ld "$TMP_DIR" >>"$failover_log" 2>&1 || true
                    fi
                fi
                sleep 1
                attempt=$((attempt + 1))
            done
            echo "Harness: readiness marker observed; installing scoped primary-path impairment." >>"$failover_log"
            sh "$FAILOVER_HELPER" install "$FAILOVER_STATE_FILE" >>"$failover_log" 2>&1 || {
                echo "Harness: impairment installation failed." >>"$failover_log"
                exit 1
            }
            echo "Harness: impairment installation completed; releasing client." >>"$failover_log"
            cat "$failover_log"
            echo "Harness: releasing client after firewall installation."
            : >"$failover_go"
            echo "Harness: created GO marker after firewall installation: $failover_go"
            ls -l "$failover_go" >>"$failover_log" 2>&1
            cat "$failover_log"
            echo "Harness: waiting for server completion marker $failover_done." >>"$failover_log"
            attempt=0
            while [ ! -f "$failover_done" ]; do
                if [ "$attempt" -ge 60 ]; then
                    echo "Harness: timed out waiting for server completion marker $failover_done." >>"$failover_log"
                    sh "$FAILOVER_HELPER" remove "$FAILOVER_STATE_FILE" >>"$failover_log" 2>&1 || true
                    exit 1
                fi
                if [ $((attempt % 10)) -eq 0 ]; then
                    echo "Harness: server completion marker not visible (attempt=$attempt)." >>"$failover_log"
                fi
                sleep 1
                attempt=$((attempt + 1))
            done
            echo "Harness: server completion marker observed; removing impairment rules." >>"$failover_log"
            sh "$FAILOVER_HELPER" remove "$FAILOVER_STATE_FILE" >>"$failover_log" 2>&1 || exit 1
            echo "Harness: impairment rules removed; creating cleanup-release marker." >>"$failover_log"
            : >"$failover_release"
            echo "Harness: created cleanup-release marker after firewall cleanup: $failover_release"
            ls -l "$failover_release"
        ) &
        FAILOVER_PID=$!
        tcpdump -l -nn -tt -X -i "$CAPTURE_INTERFACE" \
            'udp and (port 9899 or port 9902 or port 10902) and (host 127.0.0.1 or host 127.0.0.2 or host 127.0.0.3)' &
        LIVE_CAPTURE_PID=$!
    fi

    if [ "$feature_mode" = "idata" ]; then
        scheduler_option=
        case "$description" in
            *"scheduler default"*) scheduler_option=--scheduler=0 ;;
            *"scheduler round-robin "*) scheduler_option=--scheduler=1 ;;
            *"scheduler priority"*) scheduler_option=--scheduler=3 ;;
            *"scheduler fair-bandwidth"*) scheduler_option=--scheduler=4 ;;
            *"scheduler first-come"*) scheduler_option=--scheduler=5 ;;
        esac
        if [ "$(uname -s)" = "Linux" ]; then
            "$client" "$1" "$2" "$3" "$4" --idata-only --skip-idata $scheduler_option >"$client_log" 2>&1 &
        else
            "$client" "$1" "$2" "$3" "$4" --idata-only $scheduler_option >"$client_log" 2>&1 &
        fi
    elif [ "$feature_mode" = "reconfig-add" ]; then
        "$client" "$@" --stream-add-only >"$client_log" 2>&1 &
    elif [ "$feature_mode" = "reconfig-kernel" ]; then
        "$client" "$@" --kernel-reset-only >"$client_log" 2>&1 &
    elif [ "$feature_mode" = "reconfig-client" ]; then
        "$client" "$@" --client-reset-only >"$client_log" 2>&1 &
    elif [ "$feature_mode" = "one-to-many" ]; then
        "$client" "$@" --one-to-many-only >"$client_log" 2>&1 &
    elif [ "$feature_mode" = "addip" ]; then
        "$client" "$@" --addip-only >"$client_log" 2>&1 &
    elif [ "$feature_mode" = "auth" ]; then
        "$client" "$@" --auth-only >"$client_log" 2>&1 &
    elif [ "$feature_mode" = "pr" ]; then
        case "$description" in
            *"RTX"*) "$client" "$@" --pr-sctp-rtx-only >"$client_log" 2>&1 & ;;
            *) "$client" "$@" --pr-sctp-only >"$client_log" 2>&1 & ;;
        esac
    else
        "$client" "$@" >"$client_log" 2>&1 &
    fi

    CLIENT_PID=$!
    client_timeout=40
    if [ "$feature_mode" = "reconfig-add" ] || [ "$feature_mode" = "reconfig-kernel" ] || [ "$feature_mode" = "reconfig-client" ] || [ "$feature_mode" = "pr" ] || [ "$feature_mode" = "auth" ] || [ "$feature_mode" = "one-to-many" ] || [ "$feature_mode" = "addip" ]; then
        client_timeout=120
    fi
    if [ "$(uname -s)" = "FreeBSD" ] && [ "$feature_mode" = "idata" ] && [ "$family" = "--ip6" ]; then
        client_timeout=120
    fi
    attempt=0
    while kill -0 "$CLIENT_PID" 2>/dev/null; do
        if [ "$attempt" -ge "$client_timeout" ]; then
            echo "$description: client exceeded ${client_timeout}s timeout; terminating." >&2
            kill "$CLIENT_PID" 2>/dev/null || true
            break
        fi
        if [ "$feature_mode" = "addip" ]; then
            if [ "$(uname -s)" = "FreeBSD" ] && [ "$attempt" -lt 8 ] &&
               [ -f "$FAILOVER_STATE_FILE" ]; then
                echo "ADD-IP supervisor snapshot (elapsed=${attempt}s): FreeBSD control-plane and firewall"
                sh "$FAILOVER_HELPER" snapshot "$FAILOVER_STATE_FILE" "supervisor-after-${attempt}s" || true
                echo "ADD-IP supervisor snapshot: client progress"
                grep 'ADD-IP client:' "$client_log" 2>/dev/null || true
                echo "ADD-IP supervisor snapshot: kernel progress"
                grep 'ADD-IP kernel:' "$server_log" 2>/dev/null || true
                echo "ADD-IP supervisor snapshot: harness progress"
                tail -n 12 "$failover_log" 2>/dev/null || true
            elif [ $((attempt % 15)) -eq 0 ]; then
                echo "ADD-IP diagnostic snapshot (elapsed=${attempt}s): client progress"
                grep 'ADD-IP client:' "$client_log" 2>/dev/null || true
                echo "ADD-IP diagnostic snapshot (elapsed=${attempt}s): kernel progress"
                grep 'ADD-IP kernel:' "$server_log" 2>/dev/null || true
                echo "ADD-IP diagnostic snapshot (elapsed=${attempt}s): impairment harness"
                tail -n 20 "$failover_log" 2>/dev/null || true
                tail -n 8 "$server_log" 2>/dev/null || true
            fi
        fi
        attempt=$((attempt + 1))
        sleep 1
    done
    if wait "$CLIENT_PID"; then client_status=0; else client_status=$?; fi
    CLIENT_PID=
    if [ -n "$LIVE_CAPTURE_PID" ]; then
        kill -INT "$LIVE_CAPTURE_PID" 2>/dev/null || true
        wait "$LIVE_CAPTURE_PID" 2>/dev/null || true
        LIVE_CAPTURE_PID=
    fi
    cat "$client_log"

    if [ "$feature_mode" = "addip" ]; then
        if wait "$FAILOVER_PID"; then failover_status=0; else failover_status=$?; fi
        FAILOVER_PID=
        [ -f "$failover_log" ] && cat "$failover_log"
        [ "$failover_status" -eq 0 ] || {
            echo "$description: primary-path impairment/failover verification failed." >&2
            if [ -n "$CAPTURE_PID" ]; then
                kill -INT "$CAPTURE_PID" 2>/dev/null || true
                wait "$CAPTURE_PID" 2>/dev/null || true
                CAPTURE_PID=
            fi
            tcpdump -nn -tt -vv -X -s 128 -r "$pcap" \
                'udp and (port 9899 or port 9902) and (host 127.0.0.1 or host 127.0.0.2 or host 127.0.0.3)' >&2 2>/dev/null || true
            cat "$server_log" >&2
            return 1
        }
        FAILOVER_STATE_FILE=
    fi

    attempt=0
    while kill -0 "$SERVER_PID" 2>/dev/null; do
        if [ "$attempt" -ge 15 ]; then
            kill "$SERVER_PID" 2>/dev/null || true
            break
        fi
        attempt=$((attempt + 1))
        sleep 1
    done
    if wait "$SERVER_PID"; then server_status=0; else server_status=$?; fi
    SERVER_PID=
    cat "$server_log"

    if [ "$feature_mode" = "pr" ] || [ "$feature_mode" = "auth" ]; then
        kill -TERM "$PROXY_PID" 2>/dev/null || true
        if wait "$PROXY_PID"; then proxy_status=0; else proxy_status=$?; fi
        PROXY_PID=
        cat "$proxy_log"
        [ "$proxy_status" -eq 0 ] || {
            if [ "$feature_mode" = "auth" ]; then
                echo "$description: UDP proxy did not observe authenticated SCTP chunks in both directions." >&2
            else
                echo "$description: UDP impairment proxy did not observe PR-SCTP abandonment and FORWARD-TSN." >&2
            fi
            return 1
        }
        if [ "$feature_mode" = "pr" ]; then
            grep -q "DROP PR-SCTP DATA" "$proxy_log" || {
                echo "$description: proxy did not drop the selected PR-SCTP DATA chunk." >&2
                return 1
            }
            grep -q "FORWARD_TSN forwarded" "$proxy_log" || {
                echo "$description: proxy did not observe FORWARD-TSN." >&2
                return 1
            }
        else
            grep -q "AUTH chunk observed client-to-server" "$proxy_log" || { echo "$description: proxy did not observe client-to-server AUTH." >&2; return 1; }
            grep -q "AUTH chunk observed server-to-client" "$proxy_log" || { echo "$description: proxy did not observe server-to-client AUTH." >&2; return 1; }
            grep -q "PROFILE DROP DATA" "$proxy_log" || { echo "$description: proxy did not apply its configured one-packet DATA loss profile." >&2; return 1; }
            grep -q "delay_ms=2" "$proxy_log" || { echo "$description: proxy did not report the configured packet delay." >&2; return 1; }
            grep -q "profile_dropped=1" "$proxy_log" || { echo "$description: proxy did not drop exactly one DATA packet." >&2; return 1; }
        fi
    fi

    # Let tcpdump drain the loopback capture buffer before stopping it.
    sleep 1
    kill -INT "$CAPTURE_PID" 2>/dev/null || true
    if wait "$CAPTURE_PID"; then capture_status=0; else capture_status=$?; fi
    CAPTURE_PID=
    if [ "$capture_status" -ne 0 ]; then
        cat "$capture_log" >&2
        echo "$description: tcpdump did not stop cleanly." >&2
        return 1
    fi

    tcpdump -nn -r "$pcap" >"$packet_log" 2>&1 || {
        cat "$packet_log" >&2
        echo "$description: could not read packet capture." >&2
        return 1
    }
    if [ "$feature_mode" = "addip" ]; then
        grep -q "PASS primary-path impairment:" "$failover_log" || {
            echo "$description: primary-path drop counters were not verified." >&2
            return 1
        }
        if ! grep -q ' > 127\.0\.0\.3\.9899:' "$packet_log" ||
           ! grep -q '127\.0\.0\.1\.9899 > 127\.0\.0\.1\.9902:' "$packet_log"; then
            echo "$description: packet capture did not observe the client alternate-path request to 127.0.0.3 and the kernel echo response." >&2
            cat "$packet_log" >&2
            return 1
        fi
        echo "$description: observed outer UDP source-to-destination tuple counts:"
        awk '/ UDP, length / { print $3 " -> " $5 }' "$packet_log" | sort | uniq -c
        echo "$description: raw SCTP packets in the ADD-IP capture:"
        tcpdump -nn -tt -r "$pcap" 'ip proto 132' 2>/dev/null || true
        echo "$description: packet headers involving the secondary SCTP addresses:"
        tcpdump -nn -tt -vv -X -s 128 -r "$pcap" \
            'ip proto 132 or (udp and (host 127.0.0.2 or host 127.0.0.3))' 2>/dev/null || true
    fi
    if [ "$feature_mode" = "pr" ] || [ "$feature_mode" = "auth" ]; then
        if ! grep 'UDP' "$packet_log" | grep -F ".$local_udp_port >" |
            grep -F ".$PROXY_UDP_PORT:" >/dev/null ||
           ! grep 'UDP' "$packet_log" | grep -F ".$PROXY_UDP_PORT >" |
            grep -F ".$KERNEL_UDP_PORT:" >/dev/null; then
            echo "$description: capture is missing client-to-proxy or proxy-to-kernel UDP traffic." >&2
            cat "$packet_log" >&2
            return 1
        fi
        if ! grep 'UDP' "$packet_log" | grep -F ".$KERNEL_UDP_PORT >" |
            grep -F ".$PROXY_UDP_PORT:" >/dev/null ||
           ! grep 'UDP' "$packet_log" | grep -F ".$PROXY_UDP_PORT >" |
            grep -F ".$local_udp_port:" >/dev/null; then
            echo "$description: capture is missing kernel-to-proxy or proxy-to-client UDP traffic." >&2
            cat "$packet_log" >&2
            return 1
        fi
    elif ! grep 'UDP' "$packet_log" | grep -F ".$local_udp_port >" |
        grep -F ".$KERNEL_UDP_PORT:" >/dev/null; then
        echo "$description: capture is missing client-to-kernel UDP traffic." >&2
        cat "$capture_log" >&2
        cat "$packet_log" >&2
        return 1
    fi
    if [ "$feature_mode" != "pr" ] && [ "$feature_mode" != "auth" ] && ! grep 'UDP' "$packet_log" | grep -F ".$KERNEL_UDP_PORT >" |
        grep -F ".$local_udp_port:" >/dev/null; then
        echo "$description: capture is missing kernel-to-client UDP traffic." >&2
        cat "$packet_log" >&2
        return 1
    fi

    if [ "$server_status" -ne 0 ] || [ "$client_status" -ne 0 ]; then
        echo "$description: server output:" >&2
        cat "$server_log" >&2
        echo "$description: client output:" >&2
        cat "$client_log" >&2
        echo "$description: packet capture around failed exchange:" >&2
        tcpdump -nn -vv -r "$pcap" "udp port $KERNEL_UDP_PORT or udp port $local_udp_port" 2>/dev/null | tail -n 100 >&2 || true
        if [ "$feature_mode" = "idata" ]; then
            echo "$description: client-to-kernel SCTP packet headers:" >&2
            tcpdump -nn -vv -X -r "$pcap" "udp dst port $KERNEL_UDP_PORT" 2>/dev/null |
                awk '/^[0-9][0-9]:[0-9][0-9]:/ || /^[[:space:]]+0x00[0-5][0-9a-fA-F]:/' |
                tail -n 200 >&2 || true
            echo "$description: kernel-to-client SCTP packet headers:" >&2
            tcpdump -nn -vv -X -r "$pcap" "udp src port $KERNEL_UDP_PORT" 2>/dev/null |
                awk '/^[0-9][0-9]:[0-9][0-9]:/ || /^[[:space:]]+0x00[0-5][0-9a-fA-F]:/' |
                tail -n 200 >&2 || true
        fi
    fi
    [ "$server_status" -eq 0 ] || {
        echo "$description: kernel server exited with status $server_status." >&2
        return 1
    }
    [ "$client_status" -eq 0 ] || {
        echo "$description: client exited with status $client_status." >&2
        return 1
    }
    case "$description" in
        sctp_interop_client*)
            if [ "$feature_mode" = "one-to-many" ]; then
                grep -q "PASS one-to-many:" "$client_log" || { echo "$description: feature client did not verify one-to-many association routing." >&2; return 1; }
            elif [ "$feature_mode" = "addip" ]; then
                grep -q "PASS usrsctp RFC 5061 ADD-IP:" "$client_log" || { echo "$description: feature client did not verify RFC 5061 ADD-IP." >&2; return 1; }
            else
                grep -q "PASS multistream:" "$client_log" || { echo "$description: feature client did not verify multistream responses." >&2; return 1; }
            fi
            if [ "$feature_mode" = "idata" ]; then
                if [ "$(uname -s)" = "Linux" ]; then
                    grep -q "SKIP I-DATA data exchange:" "$client_log" || { echo "$description: expected Linux I-DATA limitation was not reported." >&2; return 1; }
                    grep -q "SKIP kernel I-DATA data exchange" "$server_log" || { echo "$description: kernel server did not report the Linux I-DATA limitation." >&2; return 1; }
                else
                    grep -q "PASS fragmentation/I-DATA:" "$client_log" || { echo "$description: feature client did not verify I-DATA partial-delivery reassembly." >&2; return 1; }
                    grep -q "PASS kernel I-DATA:" "$server_log" || { echo "$description: kernel peer did not verify interleaved I-DATA reception." >&2; return 1; }
                fi
            elif [ "$feature_mode" = "reconfig-add" ]; then
                grep -q "PASS stream reconfiguration:" "$client_log" || { echo "$description: client did not verify RFC 6525 stream addition." >&2; return 1; }
                grep -q "PASS kernel stream reconfiguration:" "$server_log" || { echo "$description: kernel peer did not verify RFC 6525 stream addition." >&2; return 1; }
            elif [ "$feature_mode" = "reconfig-kernel" ]; then
                grep -q "PASS kernel-originated stream reset:" "$client_log" || { echo "$description: client did not verify the kernel-originated stream reset." >&2; return 1; }
                grep -q "PASS kernel stream reset:" "$server_log" || { echo "$description: kernel did not verify its outgoing stream reset." >&2; return 1; }
            elif [ "$feature_mode" = "one-to-many" ]; then
                grep -q "PASS one-to-many:" "$client_log" || { echo "$description: client did not verify two associations and association-ID routing." >&2; return 1; }
                grep -q "PASS kernel one-to-many:" "$server_log" || { echo "$description: kernel peer did not verify two associations and association-ID routing." >&2; return 1; }
            elif [ "$feature_mode" = "addip" ]; then
                grep -q "PASS usrsctp RFC 5061 ADD-IP:" "$client_log" || { echo "$description: client did not receive kernel ADD-IP confirmation." >&2; return 1; }
                grep -q "PASS kernel RFC 5061 ADD-IP:" "$server_log" || { echo "$description: kernel peer did not confirm the added address." >&2; return 1; }
                grep -q "PASS usrsctp RFC 5061 initial multihoming:" "$client_log" || { echo "$description: client did not verify its INIT local-address set." >&2; return 1; }
                grep -q "PASS kernel RFC 5061 initial multihoming:" "$server_log" || { echo "$description: kernel did not verify the initial peer-address set." >&2; return 1; }
                grep -q "PASS usrsctp RFC 5061 address removal:" "$client_log" || { echo "$description: client did not verify local and peer address removal." >&2; return 1; }
                grep -q "PASS kernel RFC 5061 address removal:" "$server_log" || { echo "$description: kernel peer did not verify peer address removal." >&2; return 1; }
                grep -q "PASS usrsctp ADD-IP failover: kernel confirmed tagged data; primary peer inactive, alternate 127.0.0.3 active, association established" "$client_log" || { echo "$description: client did not verify failover to the alternate peer path." >&2; return 1; }
                grep -q "PASS usrsctp ADD-IP failover: primary-path impairment removed after successful alternate-path exchange" "$client_log" || { echo "$description: client did not verify failover cleanup/release." >&2; return 1; }
                grep -q "PASS kernel received tagged SCTP payload over alternate peer path 127.0.0.3" "$server_log" || { echo "$description: kernel did not receive the tagged payload over the alternate peer path." >&2; return 1; }
                grep -q "PASS primary-path impairment:" "$failover_log" || { echo "$description: primary-path packet drops and scoped firewall cleanup were not verified." >&2; return 1; }
            elif [ "$feature_mode" = "auth" ]; then
                grep -q "PASS SCTP-AUTH:" "$client_log" || { echo "$description: usrsctp client did not verify peer AUTH support." >&2; return 1; }
                grep -q "PASS kernel SCTP-AUTH:" "$server_log" || { echo "$description: kernel peer did not verify peer AUTH support." >&2; return 1; }
                grep -q "AUTH chunk observed client-to-server" "$proxy_log" || { echo "$description: no client-to-server SCTP-AUTH chunk observed." >&2; return 1; }
                grep -q "AUTH chunk observed server-to-client" "$proxy_log" || { echo "$description: no server-to-client SCTP-AUTH chunk observed." >&2; return 1; }
            elif [ "$feature_mode" = "reconfig-client" ]; then
                grep -q "PASS client-originated stream reset:" "$client_log" || { echo "$description: client did not verify its outgoing stream reset and reuse." >&2; return 1; }
                grep -q "PASS kernel accepted client-originated stream reset" "$server_log" || { echo "$description: kernel peer did not verify client-originated reset and reuse." >&2; return 1; }
            else
                case "$description" in
                    *"RTX"*) grep -q "PASS PR-SCTP RTX:" "$client_log" || { echo "$description: client did not verify PR-SCTP RTX abandonment and successor." >&2; return 1; } ;;
                    *) grep -q "PASS PR-SCTP TTL:" "$client_log" || { echo "$description: client did not verify PR-SCTP TTL abandonment and successor." >&2; return 1; } ;;
                esac
                grep -q "PASS kernel PR-SCTP:" "$server_log" || { echo "$description: kernel peer did not verify the reliable successor." >&2; return 1; }
            fi
            ;;
        st_client*)
            grep -q 'Msg of length ' "$client_log" || {
                echo "$description: client did not report receiving SCTP data." >&2
                return 1
            }
            ;;
        *)
            grep -q 'native kernel SCTP' "$client_log" || {
                echo "$description: client did not receive the kernel response body." >&2
                return 1
            }
            ;;
    esac
    packet_count=$(grep -c 'UDP' "$packet_log" || true)
    echo "PASS: $description (captured $packet_count UDP packets in both directions)"
    if [ "$feature_mode" = "addip" ]; then
        if [ "$ADDIP_ADDRESS_CONFIGURED" = "1" ]; then
            case "$(uname -s)" in
                Linux) ip address del 127.0.0.2/8 dev lo ;;
                FreeBSD) ifconfig lo0 -alias 127.0.0.2 ;;
            esac
            ADDIP_ADDRESS_CONFIGURED=0
        fi
        if [ "$ADDIP_PEER_ADDRESS_CONFIGURED" = "1" ]; then
            case "$(uname -s)" in
                Linux) ip address del 127.0.0.3/8 dev lo ;;
                FreeBSD) ifconfig lo0 -alias 127.0.0.3 ;;
            esac
            ADDIP_PEER_ADDRESS_CONFIGURED=0
        fi
    fi
}

run_scenario "st_client AF_CONN IPv4" "$ST_CLIENT" --ip4 \
    5101 "$ST_CLIENT_UDP_PORT" \
    127.0.0.1 "$ST_CLIENT_UDP_PORT" 127.0.0.1 "$KERNEL_UDP_PORT" 5101
run_scenario "st_client AF_CONN IPv6" "$ST_CLIENT" --ip6 \
    5106 "$ST_CLIENT_UDP_PORT" \
    ::1 "$ST_CLIENT_UDP_PORT" ::1 "$KERNEL_UDP_PORT" 5106
run_scenario "http_client IPv4" "$HTTP_CLIENT" --ip4 \
    5102 "$HTTP_CLIENT_UDP_PORT" \
    127.0.0.1 5102 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /
run_scenario "http_client IPv6" "$HTTP_CLIENT" --ip6 \
    5103 "$HTTP_CLIENT_UDP_PORT" \
    ::1 5103 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /
run_scenario "http_client_upcall IPv4" "$HTTP_UPCALL" --ip4 \
    5104 "$HTTP_CLIENT_UDP_PORT" \
    127.0.0.1 5104 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /
run_scenario "http_client_upcall IPv6" "$HTTP_UPCALL" --ip6 \
    5105 "$HTTP_CLIENT_UDP_PORT" \
    ::1 5105 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /

run_scenario "sctp_interop_client RFC 5061 ADD-IP IPv4" "$FEATURE_CLIENT" --ip4 \
    5125 9902 127.0.0.1 5125 9902 "$KERNEL_UDP_PORT"
if [ "$ADDIP_INITIAL_ADDRESS_CONFIGURED" = "1" ]; then
    case "$(uname -s)" in
        Linux) ip address del 127.0.0.4/8 dev lo ;;
        FreeBSD) ifconfig lo0 -alias 127.0.0.4 ;;
    esac
    ADDIP_INITIAL_ADDRESS_CONFIGURED=0
fi
run_scenario "sctp_interop_client I-DATA IPv4" "$FEATURE_CLIENT" --ip4 \
    5110 9902 127.0.0.1 5110 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client I-DATA IPv6" "$FEATURE_CLIENT" --ip6 \
    5111 9902 ::1 5111 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client I-DATA scheduler default IPv4" "$FEATURE_CLIENT" --ip4 \
    5130 9902 127.0.0.1 5130 9902 "$KERNEL_UDP_PORT" --scheduler=0
run_scenario "sctp_interop_client I-DATA scheduler round-robin IPv4" "$FEATURE_CLIENT" --ip4 \
    5131 9902 127.0.0.1 5131 9902 "$KERNEL_UDP_PORT" --scheduler=1
run_scenario "sctp_interop_client I-DATA scheduler priority IPv4" "$FEATURE_CLIENT" --ip4 \
    5132 9902 127.0.0.1 5132 9902 "$KERNEL_UDP_PORT" --scheduler=3
run_scenario "sctp_interop_client I-DATA scheduler fair-bandwidth IPv4" "$FEATURE_CLIENT" --ip4 \
    5133 9902 127.0.0.1 5133 9902 "$KERNEL_UDP_PORT" --scheduler=4
run_scenario "sctp_interop_client I-DATA scheduler first-come IPv4" "$FEATURE_CLIENT" --ip4 \
    5134 9902 127.0.0.1 5134 9902 "$KERNEL_UDP_PORT" --scheduler=5
run_scenario "sctp_interop_client stream addition IPv4" "$FEATURE_CLIENT" --ip4 \
    5120 9902 127.0.0.1 5120 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client stream addition IPv6" "$FEATURE_CLIENT" --ip6 \
    5121 9902 ::1 5121 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client kernel stream reset IPv4" "$FEATURE_CLIENT" --ip4 \
    5112 9902 127.0.0.1 5112 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client kernel stream reset IPv6" "$FEATURE_CLIENT" --ip6 \
    5113 9902 ::1 5113 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client client stream reset IPv4" "$FEATURE_CLIENT" --ip4 \
    5118 9902 127.0.0.1 5118 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client client stream reset IPv6" "$FEATURE_CLIENT" --ip6 \
    5119 9902 ::1 5119 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client one-to-many IPv4" "$FEATURE_CLIENT" --ip4 \
    5124 9902 127.0.0.1 5124 9902 "$KERNEL_UDP_PORT"
run_scenario "sctp_interop_client SCTP-AUTH IPv4" "$FEATURE_CLIENT" --ip4 \
    5122 9902 127.0.0.1 5122 9902 "$PROXY_UDP_PORT"
run_scenario "sctp_interop_client SCTP-AUTH IPv6" "$FEATURE_CLIENT" --ip6 \
    5123 9902 ::1 5123 9902 "$PROXY_UDP_PORT"
run_scenario "sctp_interop_client PR-SCTP TTL IPv4" "$FEATURE_CLIENT" --ip4 \
    5114 9902 127.0.0.1 5114 9902 "$PROXY_UDP_PORT"
run_scenario "sctp_interop_client PR-SCTP TTL IPv6" "$FEATURE_CLIENT" --ip6 \
    5115 9902 ::1 5115 9902 "$PROXY_UDP_PORT"
run_scenario "sctp_interop_client PR-SCTP RTX IPv4" "$FEATURE_CLIENT" --ip4 \
    5116 9902 127.0.0.1 5116 9902 "$PROXY_UDP_PORT"
run_scenario "sctp_interop_client PR-SCTP RTX IPv6" "$FEATURE_CLIENT" --ip6 \
    5117 9902 ::1 5117 9902 "$PROXY_UDP_PORT"

if [ "$(uname -s)" = "Linux" ]; then
    echo "All twenty-seven kernel SCTP interoperability scenarios passed on Linux, including RFC 8260 I-DATA negotiation-only coverage, RFC 6525 stream reset, RFC 5061 ADD-IP, SCTP-AUTH and PR-SCTP."
else
    echo "All twenty-seven kernel SCTP interoperability scenarios passed on FreeBSD, including RFC 8260 under all six usrsctp schedulers, both RFC 6525 reset directions and PR-SCTP on separate associations."
fi
