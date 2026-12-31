#!/bin/sh
set -eu
mode=$1
state_file=$2
[ -n "$mode" ] && [ -n "$state_file" ] || { echo "Usage: $0 install|remove state-file" >&2; exit 2; }
case "$mode" in
install)
    [ ! -e "$state_file" ] || { echo "Failover firewall state already exists: $state_file" >&2; exit 1; }
    case "$(uname -s)" in
        Linux)
            command -v iptables >/dev/null 2>&1 || { echo "iptables is required." >&2; exit 1; }
            chain="USRSCTPFO$$"
            printf 'linux %s\n' "$chain" >"$state_file"
            iptables -w -t filter -N "$chain"
            iptables -w -t filter -A "$chain" -p udp -s 127.0.0.1 --sport 9902 -d 127.0.0.1 --dport 9899 -j DROP
            iptables -w -t filter -A "$chain" -p udp -s 127.0.0.1 --sport 9899 -d 127.0.0.2 --dport 9902 -j DROP
            iptables -w -t filter -I OUTPUT 1 -j "$chain"
            iptables -w -t filter -I INPUT 1 -j "$chain"
            echo "Installed isolated iptables chain $chain for primary UDP tuple 127.0.0.1:9902 -> 127.0.0.1:9899 and 127.0.0.1:9899 -> 127.0.0.2:9902."
            ;;
        FreeBSD)
            command -v ipfw >/dev/null 2>&1 || { echo "ipfw is required." >&2; exit 1; }
            command -v kldstat >/dev/null 2>&1 || { echo "kldstat is required." >&2; exit 1; }
            module_loaded=1
            if ! kldstat -q -m ipfw; then
                kldload ipfw
                module_loaded=0
            fi
            old_enable=$(sysctl -n net.inet.ip.fw.enable)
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
                  [ "$((rule1 + 1))" = "$allow_rule" ]; do
                rule1=$((rule1 + 1))
            done
            rule2=$((rule1 + 1))
            [ "$rule2" -lt 65534 ] || { echo "Could not allocate isolated ipfw rules." >&2; exit 1; }
            printf 'freebsd %s %s %s %s %s\n' "$rule1" "$rule2" "$allow_rule" "$old_enable" "$module_loaded" >"$state_file"
            if [ "$allow_rule" != "none" ]; then ipfw -q add "$allow_rule" allow ip from any to any; fi
            ipfw -q add "$rule1" deny udp from 127.0.0.1 9902 to 127.0.0.1 9899
            ipfw -q add "$rule2" deny udp from 127.0.0.1 9899 to 127.0.0.2 9902
            if [ "$old_enable" = "0" ]; then sysctl net.inet.ip.fw.enable=1; fi
            echo "Installed isolated ipfw rules $rule1/$rule2 for primary UDP tuple 127.0.0.1:9902 -> 127.0.0.1:9899 and 127.0.0.1:9899 -> 127.0.0.2:9902."
            ;;
        *) echo "Unsupported platform for ADD-IP failover impairment." >&2; exit 1 ;;
    esac
    ;;
remove)
    [ -f "$state_file" ] || { echo "Failover firewall state is missing: $state_file" >&2; exit 1; }
    IFS=' ' read -r platform value1 value2 value3 value4 value5 <"$state_file"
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
            allow_rule=$value3
            old_enable=$value4
            module_loaded=$value5
            packets1=$(ipfw show "$rule1" 2>/dev/null | awk 'NR == 1 { print $2 }')
            packets2=$(ipfw show "$rule2" 2>/dev/null | awk 'NR == 1 { print $2 }')
            [ -n "$packets1" ] || packets1=0
            [ -n "$packets2" ] || packets2=0
            packets=$((packets1 + packets2))
            ipfw -q delete "$rule1" 2>/dev/null || true
            ipfw -q delete "$rule2" 2>/dev/null || true
            if [ "$allow_rule" != "none" ]; then ipfw -q delete "$allow_rule" 2>/dev/null || true; fi
            if [ "$old_enable" = "0" ]; then sysctl net.inet.ip.fw.enable=0; fi
            if [ "$module_loaded" = "1" ]; then kldunload ipfw; fi
            ;;
        *) echo "Invalid failover firewall state: $platform" >&2; exit 1 ;;
    esac
    rm -f "$state_file"
    [ "$packets" -gt 0 ] || { echo "No primary-path packets were dropped by the failover filter." >&2; exit 1; }
    echo "PASS primary-path impairment: dropped $packets UDP packets; scoped rules removed."
    ;;
*)
    echo "Unknown operation: $mode" >&2
    exit 2
    ;;
esac
