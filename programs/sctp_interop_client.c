#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <usrsctp.h>
#include "programs_helper.h"

#define ORDERED_COUNT 8
#define UNORDERED_COUNT 4
#define COUNT (ORDERED_COUNT + UNORDERED_COUNT)
#define MAGIC 0x53544350U
#define HEADER 12
#define SIZE 20
#define CLIENT_CONTEXT 0x13579bdfU

static void
make_message(uint8_t *p, uint8_t type, uint16_t sid, uint16_t seq, uint16_t flags)
{
    uint32_t magic = htonl(MAGIC);
    uint16_t v;

    memcpy(p, &magic, 4);
    p[4] = 1;
    p[5] = type;
    v = htons(sid); memcpy(p + 6, &v, 2);
    v = htons(seq); memcpy(p + 8, &v, 2);
    v = htons(flags); memcpy(p + 10, &v, 2);
    memcpy(p + HEADER, "SCTPTEST", 8);
}

static int
port_value(const char *s, uint16_t *p)
{
    char *end;
    long v = strtol(s, &end, 10);

    if (end == s || *end != '\0' || v < 1 || v > 65535) {
        return -1;
    }
    *p = (uint16_t)v;
    return 0;
}

static int
read_data_message(struct socket *s, uint8_t *data, size_t capacity,
                  struct sctp_rcvinfo *ri, int *association_up)
{
    for (;;) {
        socklen_t info_length = sizeof(*ri);
        unsigned int info_type = SCTP_RECVV_RCVINFO;
        int message_flags = 0;
        ssize_t length;

        memset(ri, 0, sizeof(*ri));
        length = usrsctp_recvv(s, data, capacity, NULL, NULL, ri,
                               &info_length, &info_type, &message_flags);
        if (length < 0) {
            perror("usrsctp_recvv");
            return -1;
        }
        if (message_flags & MSG_NOTIFICATION) {
            union sctp_notification *notification;

            if ((size_t)length < sizeof(struct sctp_tlv)) {
                fprintf(stderr, "truncated SCTP notification\n");
                return -1;
            }
            notification = (union sctp_notification *)data;
            if (notification->sn_header.sn_type != SCTP_ASSOC_CHANGE ||
                (size_t)length < sizeof(struct sctp_assoc_change)) {
                fprintf(stderr, "unexpected SCTP notification type %u\n",
                        (unsigned int)notification->sn_header.sn_type);
                return -1;
            }
            fprintf(stderr, "association change: state=%u outbound=%u inbound=%u length=%ld\\n",
                    (unsigned int)notification->sn_assoc_change.sac_state,
                    (unsigned int)notification->sn_assoc_change.sac_outbound_streams,
                    (unsigned int)notification->sn_assoc_change.sac_inbound_streams,
                    (long)length);
            if (notification->sn_assoc_change.sac_state != SCTP_COMM_UP) {
                fprintf(stderr, "association notification reports failed setup\\n");
                return -1;
            }
            *association_up = 1;
            continue;
        }
        if (!*association_up || info_type != SCTP_RECVV_RCVINFO ||
            !(message_flags & MSG_EOR)) {
            fprintf(stderr, "data arrived without association-up or complete receive metadata\n");
            return -1;
        }
        return (int)length;
    }
}

static int
run(const char *ip, uint16_t port, uint16_t local_udp, uint16_t remote_udp)
{
    struct sockaddr_storage peer;
    socklen_t peerlen;
    struct socket *s = NULL;
    struct sctp_initmsg init;
    struct sctp_udpencaps enc;
    struct sctp_event event;
    struct sctp_assoc_value receive_context;
    unsigned int next_ordered[4] = {0, 0, 0, 0};
    uint16_t seen = 0;
    unsigned int i;
    int association_up = 0;
    int rc = 1;

    memset(&peer, 0, sizeof(peer));
    if (strchr(ip, ':')) {
        struct sockaddr_in6 *a = (struct sockaddr_in6 *)&peer;
        a->sin6_family = AF_INET6;
        a->sin6_port = htons(port);
        if (inet_pton(AF_INET6, ip, &a->sin6_addr) != 1) return 2;
        peerlen = sizeof(*a);
    } else {
        struct sockaddr_in *a = (struct sockaddr_in *)&peer;
        a->sin_family = AF_INET;
        a->sin_port = htons(port);
        if (inet_pton(AF_INET, ip, &a->sin_addr) != 1) return 2;
        peerlen = sizeof(*a);
    }
    usrsctp_init(local_udp, NULL, debug_printf_stack);
    usrsctp_sysctl_set_sctp_blackhole(2);
    usrsctp_sysctl_set_sctp_no_csum_on_loopback(0);
    s = usrsctp_socket(peer.ss_family, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
    if (s == NULL) {
        perror("usrsctp_socket");
        goto out;
    }
    memset(&init, 0, sizeof(init));
    init.sinit_num_ostreams = 4;
    init.sinit_max_instreams = 4;
    init.sinit_max_attempts = 5;
    init.sinit_max_init_timeo = 4000;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INITMSG, &init, sizeof(init)) < 0) {
        perror("SCTP_INITMSG");
        goto out;
    }
    receive_context.assoc_id = SCTP_FUTURE_ASSOC;
    receive_context.assoc_value = CLIENT_CONTEXT;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_CONTEXT,
                           &receive_context, sizeof(receive_context)) < 0) {
        perror("SCTP_CONTEXT");
        goto out;
    }
    {
        int on = 1;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_RECVRCVINFO,
                               &on, sizeof(on)) < 0) {
            perror("SCTP_RECVRCVINFO");
            goto out;
        }
    }
    memset(&event, 0, sizeof(event));
    event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE;
    event.se_on = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("SCTP_EVENT association change");
        goto out;
    }
    memset(&enc, 0, sizeof(enc));
    enc.sue_address.ss_family = peer.ss_family;
    enc.sue_port = htons(remote_udp);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                           &enc, sizeof(enc)) < 0) {
        perror("SCTP_REMOTE_UDP_ENCAPS_PORT");
        goto out;
    }
    if (usrsctp_connect(s, (struct sockaddr *)&peer, peerlen) < 0) {
        perror("usrsctp_connect");
        goto out;
    }

    for (i = 0; i < COUNT; i++) {
        uint8_t msg[SIZE];
        struct sctp_sndinfo si;
        uint16_t sid = i < ORDERED_COUNT ? (uint16_t)(i % 4) :
                       (uint16_t)(i - ORDERED_COUNT);
        uint16_t flags = i >= ORDERED_COUNT ? 1 : 0;

        make_message(msg, 1, sid, (uint16_t)i, flags);
        memset(&si, 0, sizeof(si));
        si.snd_sid = sid;
        si.snd_flags = flags ? SCTP_UNORDERED : 0;
        si.snd_ppid = htonl(MAGIC);
        si.snd_context = i + 1;
        if (usrsctp_sendv(s, msg, sizeof(msg), NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) != SIZE) {
            perror("usrsctp_sendv");
            goto out;
        }
    }

    for (i = 0; i < COUNT; i++) {
        uint8_t msg[128];
        struct sctp_rcvinfo ri;
        int length = read_data_message(s, msg, sizeof(msg), &ri, &association_up);
        uint32_t magic;
        uint16_t v, seq, sid, flags;

        if (length != SIZE) {
            fprintf(stderr, "unexpected SCTP message length %d\n", length);
            goto out;
        }
        memcpy(&magic, msg, 4);
        memcpy(&v, msg + 8, 2);
        seq = ntohs(v);
        if (seq >= COUNT || (seen & (uint16_t)(1U << seq))) {
            fprintf(stderr, "duplicate or invalid response sequence %u\n", seq);
            goto out;
        }
        sid = seq < ORDERED_COUNT ? (uint16_t)(seq % 4) :
              (uint16_t)(seq - ORDERED_COUNT);
        flags = seq >= ORDERED_COUNT ? 1 : 0;
        memcpy(&v, msg + 6, 2);
        if (ntohl(magic) != MAGIC || msg[4] != 1 || msg[5] != 2 ||
            ntohs(v) != sid || ri.rcv_sid != sid ||
            ri.rcv_ppid != htonl(MAGIC) || ri.rcv_context != CLIENT_CONTEXT ||
            (((ri.rcv_flags & SCTP_UNORDERED) != 0) != (flags != 0)) ||
            memcmp(msg + HEADER, "SCTPTEST", 8) != 0) {
            fprintf(stderr, "reply payload or stream metadata mismatch for sequence %u\n", seq);
            goto out;
        }
        if (seq < ORDERED_COUNT && seq / 4 != next_ordered[sid]++) {
            fprintf(stderr, "ordered stream %u delivered out of order\n", sid);
            goto out;
        }
        seen |= (uint16_t)(1U << seq);
    }
    if (seen != (uint16_t)((1U << COUNT) - 1)) {
        fprintf(stderr, "not all SCTP responses were received\n");
        goto out;
    }
    if (usrsctp_shutdown(s, SHUT_WR) < 0) {
        perror("usrsctp_shutdown");
        goto out;
    }
    {
        uint8_t discard[128];
        int shutdown_complete = 0;

        for (;;) {
            struct sctp_rcvinfo ri;
            socklen_t info_length = sizeof(ri);
            unsigned int info_type = SCTP_RECVV_RCVINFO;
            int message_flags = 0;
            ssize_t n;

            n = usrsctp_recvv(s, discard, sizeof(discard), NULL, NULL,
                              &ri, &info_length, &info_type, &message_flags);
            if (n < 0) {
                perror("usrsctp_recvv during shutdown");
                goto out;
            }
            if (n == 0) {
                break;
            }
            if (message_flags & MSG_NOTIFICATION) {
                union sctp_notification *notification =
                    (union sctp_notification *)discard;
                if ((size_t)n < sizeof(struct sctp_tlv)) {
                    fprintf(stderr, "truncated notification during shutdown\\n");
                    goto out;
                }
                if (notification->sn_header.sn_type == SCTP_SHUTDOWN_EVENT) {
                    continue;
                }
                if (notification->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
                    (size_t)n >= sizeof(struct sctp_assoc_change) &&
                    notification->sn_assoc_change.sac_state == SCTP_SHUTDOWN_COMP) {
                    shutdown_complete = 1;
                    continue;
                }
                fprintf(stderr, "unexpected notification during shutdown: type=%u\\n",
                        (unsigned int)notification->sn_header.sn_type);
                goto out;
            }
            fprintf(stderr, "unexpected application data during shutdown\\n");
            goto out;
        }
        if (!shutdown_complete) {
            fprintf(stderr, "missing SCTP shutdown-complete notification\\n");
            goto out;
        }
    }
    puts("PASS multistream: four streams, ordered sequence, unordered messages, PPID/context and association notification verified");
    rc = 0;
out:
    if (s != NULL) {
        usrsctp_close(s);
    }
    while (usrsctp_finish() != 0) {
        sleep(1);
    }
    return rc;
}

int
main(int argc, char **argv)
{
    uint16_t port, local_udp, remote_udp;

    if (argc != 5 || port_value(argv[2], &port) ||
        port_value(argv[3], &local_udp) || port_value(argv[4], &remote_udp)) {
        fprintf(stderr, "Usage: %s address sctp-port local-udp-port remote-udp-port\n", argv[0]);
        return 2;
    }
    return run(argv[1], port, local_udp, remote_udp);
}
