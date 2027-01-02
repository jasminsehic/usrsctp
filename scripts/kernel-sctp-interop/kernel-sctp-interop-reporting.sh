# Reporting helpers for the parallel kernel SCTP interoperability runner.
# GitHub Actions recognizes ::group:: / ::endgroup:: as collapsible log sections.
# These functions use the runner's global scenario and results variables.

SCENARIO_LOG_GROUP_OPEN=0

report_scenario_start()
{
    case "$scenario_mode" in
        baseline-st)
            scenario_rfc="RFC 9260"
            scenario_purpose="Verify SCTP association establishment and bidirectional data exchange using the AF_CONN client."
            ;;
        baseline-http)
            scenario_rfc="RFC 9260"
            scenario_purpose="Verify HTTP request/response data exchange over a native-kernel SCTP association."
            ;;
        baseline-upcall)
            scenario_rfc="RFC 9260"
            scenario_purpose="Verify SCTP data exchange through the non-blocking upcall client."
            ;;
        addip)
            scenario_rfc="RFC 5061"
            scenario_purpose="Verify dynamic address addition and peer-address/path management."
            ;;
        idata)
            scenario_rfc="RFC 8260"
            scenario_purpose="Verify I-DATA negotiation and, where supported, message interleaving with the selected stream scheduler."
            ;;
        reconfig-add)
            scenario_rfc="RFC 6525"
            scenario_purpose="Verify dynamic addition of outbound SCTP streams."
            ;;
        reconfig-kernel)
            scenario_rfc="RFC 6525"
            scenario_purpose="Verify reset of kernel-originated outgoing streams and peer notification."
            ;;
        reconfig-client)
            scenario_rfc="RFC 6525"
            scenario_purpose="Verify reset of usrsctp-originated outgoing streams and peer notification."
            ;;
        one-to-many)
            scenario_rfc="RFC 6458"
            scenario_purpose="Verify one-to-many SOCK_SEQPACKET operation and per-association message routing."
            ;;
        auth)
            scenario_rfc="RFC 4895"
            scenario_purpose="Verify SCTP-AUTH negotiation and authenticated chunk exchange."
            ;;
        pr)
            scenario_rfc="RFC 3758 / RFC 7496"
            if [ "$scenario_variant" = "ttl" ]; then
                scenario_purpose="Verify timed-reliability PR-SCTP policy, abandonment and reliable successor delivery."
            else
                scenario_purpose="Verify retransmission-count PR-SCTP policy, abandonment and reliable successor delivery."
            fi
            ;;
        *)
            scenario_rfc="SCTP"
            scenario_purpose="Verify the scenario's declared SCTP interoperability behavior."
            ;;
    esac
    case "$family" in
        --ip4) scenario_family="IPv4" ;;
        --ip6) scenario_family="IPv6" ;;
        *) scenario_family="$family" ;;
    esac
    case "$expected_platform" in
        both-platforms) scenario_expectation="Full scenario checks on Linux and FreeBSD" ;;
        linux-negotiation-only) scenario_expectation="Linux: I-DATA negotiation only; FreeBSD: payload/interleaving checks" ;;
        *) scenario_expectation="$expected_platform" ;;
    esac
    case "$scenario_variant" in
        none) scenario_variant_label="none" ;;
        standard) scenario_variant_label="standard I-DATA behavior" ;;
        scheduler-default) scenario_variant_label="default scheduler" ;;
        scheduler-round-robin) scenario_variant_label="round-robin scheduler" ;;
        scheduler-priority) scenario_variant_label="priority scheduler" ;;
        scheduler-fair-bandwidth) scenario_variant_label="fair-bandwidth scheduler" ;;
        scheduler-first-come) scenario_variant_label="first-come scheduler" ;;
        ttl) scenario_variant_label="timed reliability (TTL)" ;;
        rtx) scenario_variant_label="retransmission-count reliability (RTX)" ;;
        *) scenario_variant_label="$scenario_variant" ;;
    esac
    client_name=${client##*/}
    printf '::group::[%02d/%02d] %s [%s] | id=%s\n' \
        "$SCENARIO_INDEX" "$SCENARIO_TOTAL" "$description" "$scenario_rfc" "$scenario_id"
    SCENARIO_LOG_GROUP_OPEN=1
    printf 'Purpose: %s\n' "$scenario_purpose"
    printf 'Standards: %s; UDP encapsulation: RFC 6951\n' "$scenario_rfc"
    printf 'Client/module: %s\n' "$client_name"
    printf 'Address family: %s\n' "$scenario_family"
    printf 'Feature mode: %s\n' "$scenario_mode"
    printf 'Variant: %s\n' "$scenario_variant_label"
    printf 'Kernel peer: %s\n' "$(uname -s)"
    printf 'Expected platform behavior: %s\n' "$scenario_expectation"
    printf 'SCTP port: %s\n' "$sctp_port"
    printf 'UDP encapsulation ports: client/local=%s, kernel=%s\n' "$local_udp_port" "$KERNEL_UDP_PORT"
    printf 'RUN %s | %s | %s | mode=%s variant=%s family=%s SCTP-port=%s local-UDP-port=%s\n' \
        "$scenario_id" "$description" "$scenario_rfc" "$scenario_mode" "$scenario_variant" \
        "$scenario_family" "$sctp_port" "$local_udp_port" >>"$RESULTS_DIR/summary.txt"
}
report_scenario_pass()
{
    scenario_elapsed=$(( $(date +%s) - CURRENT_SCENARIO_START ))
    SCENARIO_PASSED=$((SCENARIO_PASSED + 1))
    status_detail=
    if [ "$feature_mode" = "idata" ] && [ "$expected_platform" = "linux-negotiation-only" ] && [ "$(uname -s)" = "Linux" ]; then
        status_detail="; I-DATA payload SKIP (negotiation only)"
        SCENARIO_SKIPPED=$((SCENARIO_SKIPPED + 1))
        printf 'I-DATA payload check: SKIP (Linux acceptance is negotiation-only)\n'
    fi
    if [ "$SCENARIO_LOG_GROUP_OPEN" -eq 1 ]; then
        printf '::endgroup::\n'
        SCENARIO_LOG_GROUP_OPEN=0
    fi
    printf '[%02d/%02d] PASS %s [%s] | id=%s | elapsed=%ss | packets=%s%s\n' \
        "$SCENARIO_INDEX" "$SCENARIO_TOTAL" "$description" "$scenario_rfc" "$scenario_id" "$scenario_elapsed" "$packet_count" "$status_detail"
    printf 'PASS %s [%s] elapsed=%ss packets=%s%s\n' \
        "$description" "$scenario_rfc" "$scenario_elapsed" "$packet_count" "$status_detail" >>"$RESULTS_DIR/summary.txt"
}

on_exit()
{
    exit_status=$1
    trap - 0
    if [ "$exit_status" -ne 0 ] && [ -n "$CURRENT_SCENARIO_ID" ]; then
        scenario_elapsed=$(( $(date +%s) - CURRENT_SCENARIO_START ))
        if [ "$SCENARIO_LOG_GROUP_OPEN" -eq 1 ]; then
            printf 'Scenario failed at stage: %s\n' "$CURRENT_STAGE"
            printf '::endgroup::\n'
            SCENARIO_LOG_GROUP_OPEN=0
        fi
        printf '[%02d/%02d] FAIL %s [%s] | id=%s | stage=%s | elapsed=%ss\n' \
            "$SCENARIO_INDEX" "$SCENARIO_TOTAL" "$description" "$scenario_rfc" "$CURRENT_SCENARIO_ID" "$CURRENT_STAGE" "$scenario_elapsed"
        printf 'FAIL %s [%s] stage=%s elapsed=%ss\n' \
            "$description" "$scenario_rfc" "$CURRENT_STAGE" "$scenario_elapsed" >>"$RESULTS_DIR/summary.txt"
        SCENARIO_FAILED=1
    elif [ "$SCENARIO_LOG_GROUP_OPEN" -eq 1 ]; then
        printf 'Scenario ended without a recorded PASS. Exit status: %s\n' "$exit_status"
        printf '::endgroup::\n'
        SCENARIO_LOG_GROUP_OPEN=0
    fi
    if [ "$exit_status" -ne 0 ]; then
        scenario_number=0
        for pending_id in $SCENARIO_IDS; do
            scenario_number=$((scenario_number + 1))
            if [ "$scenario_number" -gt "$SCENARIO_INDEX" ]; then
                printf '[--/%02d] NOT RUN %s\n' "$SCENARIO_TOTAL" "$pending_id"
            fi
        done
    fi
    printf '\nSummary: %s passed, %s failed, %s payload checks skipped (of %s scenarios).\n' \
        "$SCENARIO_PASSED" "$SCENARIO_FAILED" "$SCENARIO_SKIPPED" "$SCENARIO_TOTAL"
    if [ -n "$RESULTS_DIR" ]; then printf 'Diagnostic evidence retained at: %s\n' "$RESULTS_DIR"; fi
    cleanup
    exit "$exit_status"
}
