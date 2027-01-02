run_scenario "baseline-st-client-ipv4" "baseline-st" "none" "both-platforms" "SCTP association and data exchange - IPv4 (AF_CONN / st_client)" "$ST_CLIENT" --ip4 \
    5101 "$ST_CLIENT_UDP_PORT" \
    127.0.0.1 "$ST_CLIENT_UDP_PORT" 127.0.0.1 "$KERNEL_UDP_PORT" 5101
run_scenario "baseline-st-client-ipv6" "baseline-st" "none" "both-platforms" "SCTP association and data exchange - IPv6 (AF_CONN / st_client)" "$ST_CLIENT" --ip6 \
    5106 "$ST_CLIENT_UDP_PORT" \
    ::1 "$ST_CLIENT_UDP_PORT" ::1 "$KERNEL_UDP_PORT" 5106
run_scenario "baseline-http-client-ipv4" "baseline-http" "none" "both-platforms" "HTTP request/response over SCTP - IPv4 (http_client)" "$HTTP_CLIENT" --ip4 \
    5102 "$HTTP_CLIENT_UDP_PORT" \
    127.0.0.1 5102 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /
run_scenario "baseline-http-client-ipv6" "baseline-http" "none" "both-platforms" "HTTP request/response over SCTP - IPv6 (http_client)" "$HTTP_CLIENT" --ip6 \
    5103 "$HTTP_CLIENT_UDP_PORT" \
    ::1 5103 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /
run_scenario "baseline-http-upcall-ipv4" "baseline-upcall" "none" "both-platforms" "Non-blocking upcall SCTP data exchange - IPv4 (http_client_upcall)" "$HTTP_UPCALL" --ip4 \
    5104 "$HTTP_CLIENT_UDP_PORT" \
    127.0.0.1 5104 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /
run_scenario "baseline-http-upcall-ipv6" "baseline-upcall" "none" "both-platforms" "Non-blocking upcall SCTP data exchange - IPv6 (http_client_upcall)" "$HTTP_UPCALL" --ip6 \
    5105 "$HTTP_CLIENT_UDP_PORT" \
    ::1 5105 0 "$HTTP_CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" /

run_scenario "addip-ipv4" "addip" "none" "both-platforms" "Dynamic address addition and path management - IPv4" "$FEATURE_CLIENT" --ip4 \
    5125 9902 127.0.0.1 5125 9902 "$KERNEL_UDP_PORT"
run_scenario "idata-ipv4" "idata" "standard" "linux-negotiation-only" "I-DATA message interleaving - IPv4" "$FEATURE_CLIENT" --ip4 \
    5110 9902 127.0.0.1 5110 9902 "$KERNEL_UDP_PORT"
run_scenario "idata-ipv6" "idata" "standard" "linux-negotiation-only" "I-DATA message interleaving - IPv6" "$FEATURE_CLIENT" --ip6 \
    5111 9902 ::1 5111 9902 "$KERNEL_UDP_PORT"
run_scenario "idata-scheduler-default-ipv4" "idata" "scheduler-default" "linux-negotiation-only" "I-DATA interleaving with the default scheduler - IPv4" "$FEATURE_CLIENT" --ip4 \
    5130 9902 127.0.0.1 5130 9902 "$KERNEL_UDP_PORT" --scheduler=0
run_scenario "idata-scheduler-round-robin-ipv4" "idata" "scheduler-round-robin" "linux-negotiation-only" "I-DATA interleaving with the round-robin scheduler - IPv4" "$FEATURE_CLIENT" --ip4 \
    5131 9902 127.0.0.1 5131 9902 "$KERNEL_UDP_PORT" --scheduler=1
run_scenario "idata-scheduler-priority-ipv4" "idata" "scheduler-priority" "linux-negotiation-only" "I-DATA interleaving with the priority scheduler - IPv4" "$FEATURE_CLIENT" --ip4 \
    5132 9902 127.0.0.1 5132 9902 "$KERNEL_UDP_PORT" --scheduler=3
run_scenario "idata-scheduler-fair-bandwidth-ipv4" "idata" "scheduler-fair-bandwidth" "linux-negotiation-only" "I-DATA interleaving with the fair-bandwidth scheduler - IPv4" "$FEATURE_CLIENT" --ip4 \
    5133 9902 127.0.0.1 5133 9902 "$KERNEL_UDP_PORT" --scheduler=4
run_scenario "idata-scheduler-first-come-ipv4" "idata" "scheduler-first-come" "linux-negotiation-only" "I-DATA interleaving with the first-come scheduler - IPv4" "$FEATURE_CLIENT" --ip4 \
    5134 9902 127.0.0.1 5134 9902 "$KERNEL_UDP_PORT" --scheduler=5
run_scenario "stream-add-ipv4" "reconfig-add" "none" "both-platforms" "Add outbound SCTP streams - IPv4" "$FEATURE_CLIENT" --ip4 \
    5120 9902 127.0.0.1 5120 9902 "$KERNEL_UDP_PORT"
run_scenario "stream-add-ipv6" "reconfig-add" "none" "both-platforms" "Add outbound SCTP streams - IPv6" "$FEATURE_CLIENT" --ip6 \
    5121 9902 ::1 5121 9902 "$KERNEL_UDP_PORT"
run_scenario "kernel-reset-ipv4" "reconfig-kernel" "none" "both-platforms" "Reset kernel-originated outgoing streams - IPv4" "$FEATURE_CLIENT" --ip4 \
    5112 9902 127.0.0.1 5112 9902 "$KERNEL_UDP_PORT"
run_scenario "kernel-reset-ipv6" "reconfig-kernel" "none" "both-platforms" "Reset kernel-originated outgoing streams - IPv6" "$FEATURE_CLIENT" --ip6 \
    5113 9902 ::1 5113 9902 "$KERNEL_UDP_PORT"
run_scenario "client-reset-ipv4" "reconfig-client" "none" "both-platforms" "Reset usrsctp-originated outgoing streams - IPv4" "$FEATURE_CLIENT" --ip4 \
    5118 9902 127.0.0.1 5118 9902 "$KERNEL_UDP_PORT"
run_scenario "client-reset-ipv6" "reconfig-client" "none" "both-platforms" "Reset usrsctp-originated outgoing streams - IPv6" "$FEATURE_CLIENT" --ip6 \
    5119 9902 ::1 5119 9902 "$KERNEL_UDP_PORT"
run_scenario "one-to-many-ipv4" "one-to-many" "none" "both-platforms" "One-to-many SCTP socket with multiple associations - IPv4" "$FEATURE_CLIENT" --ip4 \
    5124 9902 127.0.0.1 5124 9902 "$KERNEL_UDP_PORT"
run_scenario "auth-ipv4" "auth" "none" "both-platforms" "SCTP-AUTH negotiation and authenticated chunks - IPv4" "$FEATURE_CLIENT" --ip4 \
    5122 9902 127.0.0.1 5122 9902 "$PROXY_UDP_PORT"
run_scenario "auth-ipv6" "auth" "none" "both-platforms" "SCTP-AUTH negotiation and authenticated chunks - IPv6" "$FEATURE_CLIENT" --ip6 \
    5123 9902 ::1 5123 9902 "$PROXY_UDP_PORT"
run_scenario "pr-ttl-ipv4" "pr" "ttl" "both-platforms" "PR-SCTP timed reliability (TTL) - IPv4" "$FEATURE_CLIENT" --ip4 \
    5114 9902 127.0.0.1 5114 9902 "$PROXY_UDP_PORT"
run_scenario "pr-ttl-ipv6" "pr" "ttl" "both-platforms" "PR-SCTP timed reliability (TTL) - IPv6" "$FEATURE_CLIENT" --ip6 \
    5115 9902 ::1 5115 9902 "$PROXY_UDP_PORT"
run_scenario "pr-rtx-ipv4" "pr" "rtx" "both-platforms" "PR-SCTP retransmission-count reliability (RTX) - IPv4" "$FEATURE_CLIENT" --ip4 \
    5116 9902 127.0.0.1 5116 9902 "$PROXY_UDP_PORT"
run_scenario "pr-rtx-ipv6" "pr" "rtx" "both-platforms" "PR-SCTP retransmission-count reliability (RTX) - IPv6" "$FEATURE_CLIENT" --ip6 \
    5117 9902 ::1 5117 9902 "$PROXY_UDP_PORT"
