#!/bin/sh
set -eu
mode=$1
state_file=$2
[ -n "$mode" ] && [ -n "$state_file" ] || { echo "Usage: $0 install|remove state-file" >&2; exit 2; }

freebsd_delayed_snapshot()
{
    label=$1
    echo "FreeBSD firewall: delayed snapshot ($label):"
    date
    echo "FreeBSD firewall: SSH sockets:"
    sockstat -4 -c -p 22 2>&1 || true
    echo "FreeBSD firewall: numbered rule counters:"
    ipfw -a list 2>&1 || true
    echo "FreeBSD firewall: dynamic states:"
    ipfw -d show 2>&1 || true
    echo "FreeBSD firewall: skipping process-table enumeration in the periodic supervisor snapshot (ps -axww blocked the guest during the ADD-IP exchange)."
    echo "FreeBSD firewall: kernel messages (last 12):"
    dmesg -a 2>&1 | tail -n 12 || true
}
freebsd_control_plane_snapshot()
{
    label=$1
    echo "FreeBSD firewall: control-plane snapshot ($label):"
    echo "FreeBSD firewall: SSH sockets (sockstat -4 -c -p 22):"
    sockstat -4 -c -p 22 2>&1 || true
    if [ "$label" = "before-remove" ]; then
        echo "FreeBSD firewall: skipping UDP socket enumeration during teardown."
    else
        echo "FreeBSD firewall: UDP control and SCTP-encapsulation sockets:"
        sockstat -4 -u 2>&1 | awk 'NR == 1 || /:10902|:9899|:9902/'
        netstat -an -p udp 2>&1 | awk 'NR == 1 || /[.]10902|[.]9899|[.]9902/'
    fi
    echo "FreeBSD firewall: TCP sockets involving port 22:"
    netstat -an -p tcp 2>&1 | awk 'NR == 1 || $4 ~ /[.]22$/ || $5 ~ /[.]22$/'
    echo "FreeBSD firewall: numbered rule counters:"
    ipfw -a list 2>&1 || true
    echo "FreeBSD firewall: dynamic states:"
    ipfw -d show 2>&1 || true
    echo "FreeBSD firewall: loopback interface:"
    ifconfig lo0 2>&1 || true
    echo "FreeBSD firewall: kernel messages (last 25):"
    dmesg -a 2>&1 | tail -n 25 || true
    echo "FreeBSD firewall: relevant process states:"
    ps -axww -o pid,state,wchan,command 2>&1 | grep -E 'test_kernel_sctp_server|sctp_interop_client|tcpdump|COMMAND' | grep -v grep || true
}
case "$mode" in
install)
    [ ! -e "$state_file" ] || { echo "Failover firewall state already exists: $state_file" >&2; exit 1; }
    case "$(uname -s)" in
        Linux)
            command -v iptables >/dev/null 2>&1 || { echo "iptables is required." >&2; exit 1; }
            chain="USRSCTPFO$$"
            printf 'linux %s\n' "$chain" >"$state_file"
            iptables -w -t filter -N "$chain"
            iptables -w -t filter -A "$chain" -p udp --sport 9902 -d 127.0.0.1 --dport 9899 -j DROP
            iptables -w -t filter -A "$chain" -p udp -s 127.0.0.1 --sport 9899 --dport 9902 -j DROP
            iptables -w -t filter -I OUTPUT 1 -j "$chain"
            iptables -w -t filter -I INPUT 1 -j "$chain"
            echo "Installed isolated iptables chain $chain to drop both directions of primary peer 127.0.0.1:9902 <-> 127.0.0.1:9899."
            ;;
        FreeBSD)
            command -v ipfw >/dev/null 2>&1 || { echo "ipfw is required." >&2; exit 1; }
            command -v kldstat >/dev/null 2>&1 || { echo "kldstat is required." >&2; exit 1; }
            module_loaded=0
            if ! kldstat -q -m ipfw; then
                echo "FreeBSD firewall: loading ipfw module."
                kldload ipfw
                module_loaded=1
                echo "FreeBSD firewall: ipfw module loaded."
            else
                echo "FreeBSD firewall: ipfw module already loaded."
            fi
            old_enable=$(sysctl -n net.inet.ip.fw.enable)
            echo "FreeBSD firewall: prior enabled state=$old_enable."
            freebsd_control_plane_snapshot before-install
            allow_rule=none
            if [ "$old_enable" = "0" ]; then
                if ! ipfw list | awk 'NF && $1 != 65535 { found=1 } END { exit found ? 1 : 0 }'; then
                    echo "Refusing to enable disabled ipfw with pre-existing custom rules." >&2
                    exit 1
                fi
                allow_rule=65534
            fi
            rules=$(ipfw list | awk '{print $1}')
            rule1=61000
            while printf '%s\n' "$rules" | grep -qx "$rule1" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 1))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 2))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 3))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 4))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 5))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 6))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 7))" ||
                  printf '%s\n' "$rules" | grep -qx "$((rule1 + 8))" ||
                  [ "$((rule1 + 8))" = "$allow_rule" ]; do
                rule1=$((rule1 + 1))
            done
            rule2=$((rule1 + 1))
            rule3=$((rule1 + 2))
            rule4=$((rule1 + 3))
            rule5=$((rule1 + 4))
            rule6=$((rule1 + 5))
            rule7=$((rule1 + 6))
            rule8=$((rule1 + 7))
            rule9=$((rule1 + 8))
            [ "$rule9" -lt 65534 ] || { echo "Could not allocate isolated ipfw rules." >&2; exit 1; }
            printf 'freebsd %s %s %s %s %s %s %s %s %s %s %s %s\n' "$rule1" "$rule2" "$rule3" "$rule4" "$rule5" "$rule6" "$rule7" "$rule8" "$rule9" "$allow_rule" "$old_enable" "$module_loaded" >"$state_file"
            if [ "$allow_rule" != "none" ]; then
                echo "FreeBSD firewall: adding temporary allow-all rule $allow_rule."
                ipfw -q add "$allow_rule" allow ip from any to any
            fi
            echo "FreeBSD firewall: explicitly allowing inbound SSH with rule $rule1."
            ipfw -q add "$rule1" allow tcp from any to any 22
            echo "FreeBSD firewall: explicitly allowing outbound SSH with rule $rule2."
            ipfw -q add "$rule2" allow tcp from any 22 to any
            echo "FreeBSD firewall: allowing kernel-to-client control UDP port 10902 with rule $rule3."
            ipfw -q add "$rule3" allow udp from 127.0.0.1 to 127.0.0.1 10902
            echo "FreeBSD firewall: allowing client-to-kernel control UDP port 10902 with rule $rule4."
            ipfw -q add "$rule4" allow udp from 127.0.0.1 10902 to 127.0.0.1
            echo "FreeBSD firewall: allowing alternate SCTP path to 127.0.0.3:9899 with rule $rule5."
            ipfw -q add "$rule5" allow udp from any to 127.0.0.3 9899
            echo "FreeBSD firewall: allowing alternate SCTP path from 127.0.0.3:9899 with rule $rule6."
            ipfw -q add "$rule6" allow udp from 127.0.0.3 9899 to any
            echo "FreeBSD firewall: adding primary-path drop rule $rule7."
            ipfw -q add "$rule7" deny udp from any 9902 to 127.0.0.1 9899 out via lo0
            echo "FreeBSD firewall: adding reverse primary-path drop rule $rule8."
            ipfw -q add "$rule8" deny udp from 127.0.0.1 9899 to any 9902 out via lo0
            echo "FreeBSD firewall: allowing all traffic not matched by the scoped drop rules with rule $rule9."
            ipfw -q add "$rule9" allow ip from any to any
            if [ "$old_enable" = "0" ]; then
                echo "FreeBSD firewall: enabling ipfw."
                sysctl net.inet.ip.fw.enable=1
            fi
            echo "FreeBSD firewall: active rules:"
            ipfw list
            echo "Installed isolated ipfw rules $rule7-$rule8 to drop both directions of primary peer 127.0.0.1:9902 <-> 127.0.0.1:9899; SSH, control UDP and alternate SCTP path explicitly allowed by $rule1-$rule6."
            freebsd_control_plane_snapshot after-install
            ;;
        *) echo "Unsupported platform for ADD-IP failover impairment." >&2; exit 1 ;;
    esac
    ;;
snapshot)
    [ -f "$state_file" ] || { echo "Failover firewall state is missing: $state_file" >&2; exit 1; }
    IFS=' ' read -r platform value1 value2 value3 value4 value5 value6 value7 value8 value9 value10 value11 value12 <"$state_file"
    [ "$platform" = "freebsd" ] || { echo "Snapshots are supported only for FreeBSD." >&2; exit 1; }
    freebsd_delayed_snapshot "${3:-delayed}"
    ;;
remove)
    [ -f "$state_file" ] || { echo "Failover firewall state is missing: $state_file" >&2; exit 1; }
    IFS=' ' read -r platform value1 value2 value3 value4 value5 value6 value7 value8 value9 value10 value11 value12 <"$state_file"
    case "$platform" in
        linux)
            chain=$value1
            packets=$(iptables -w -t filter -L "$chain" -v -x -n 2>/dev/null | awk 'NR > 2 { total += $1 } END { print total + 0 }')
            iptables -w -t filter -D OUTPUT -j "$chain" 2>/dev/null || true
            iptables -w -t filter -D INPUT -j "$chain" 2>/dev/null || true
            iptables -w -t filter -F "$chain" 2>/dev/null || true
            iptables -w -t filter -X "$chain" 2>/dev/null || true
            ;;
        freebsd)
            rule1=$value1
            rule2=$value2
            rule3=$value3
            rule4=$value4
            rule5=$value5
            rule6=$value6
            rule7=$value7
            rule8=$value8
            rule9=$value9
            allow_rule=$value10
            old_enable=$value11
            module_loaded=$value12
            packets_out=$(ipfw show "$rule7" 2>/dev/null | awk 'NR == 1 { print $2 }')
            packets_in=$(ipfw show "$rule8" 2>/dev/null | awk 'NR == 1 { print $2 }')
            packets=$((${packets_out:-0} + ${packets_in:-0}))
            echo "FreeBSD firewall: final primary-path drop counters:"
            ipfw show "$rule7" 2>&1 || true
            ipfw show "$rule8" 2>&1 || true
            [ -n "$packets" ] || packets=0
            echo "FreeBSD firewall: removing SCTP impairment and control rules."
            if [ "$old_enable" = "0" ]; then
                ipfw -q delete "$rule1" 2>/dev/null || true
                ipfw -q delete "$rule2" 2>/dev/null || true
            else
                echo "FreeBSD firewall: retaining narrow SSH allow rules $rule1-$rule2 until the ephemeral QEMU guest is torn down."
            fi
            ipfw -q delete "$rule3" 2>/dev/null || true
            ipfw -q delete "$rule4" 2>/dev/null || true
            ipfw -q delete "$rule5" 2>/dev/null || true
            ipfw -q delete "$rule6" 2>/dev/null || true
            ipfw -q delete "$rule7" 2>/dev/null || true
            ipfw -q delete "$rule8" 2>/dev/null || true
            ipfw -q delete "$rule9" 2>/dev/null || true
            if [ "$allow_rule" != "none" ]; then ipfw -q delete "$allow_rule" 2>/dev/null || true; fi
            echo "FreeBSD firewall: SCTP impairment rules removed; SSH control-plane rules retained only when the firewall was already enabled."
            if [ "$old_enable" = "0" ]; then sysctl net.inet.ip.fw.enable=0; fi
            if [ "$module_loaded" = "1" ]; then
                echo "FreeBSD firewall: unloading ipfw module loaded by this helper."
                kldunload ipfw
            fi
            ;;
        *) echo "Invalid failover firewall state: $platform" >&2; exit 1 ;;
    esac
    rm -f "$state_file"
    [ "$packets" -gt 0 ] || { echo "No primary-path packets were dropped by the failover filter." >&2; exit 1; }
    echo "PASS primary-path impairment: dropped $packets UDP packets (client-to-kernel=${packets_out:-not-applicable}, kernel-to-client=${packets_in:-not-applicable}); scoped rules removed."
    ;;
*)
    echo "Unknown operation: $mode" >&2
    exit 2
    ;;
esac
