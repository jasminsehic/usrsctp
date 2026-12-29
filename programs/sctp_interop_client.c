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

#define COUNT 6
#define MAGIC 0x53544350U
#define HEADER 12
#define SIZE 20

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
    if (end == s || *end != '\0' || v < 1 || v > 65535) return -1;
    *p = (uint16_t)v;
    return 0;
}

static int
run(const char *ip, uint16_t port, uint16_t local_udp, uint16_t remote_udp)
{
    struct sockaddr_storage peer;
    socklen_t peerlen;
    struct socket *s = NULL;
    struct sctp_initmsg init;
    struct sctp_udpencaps enc;
    unsigned int i;
    int rc = 1;

    memset(&peer, 0, sizeof(peer));
    if (strchr(ip, ':')) {
        struct sockaddr_in6 *a = (struct sockaddr_in6 *)&peer;
        a->sin6_family = AF_INET6; a->sin6_port = htons(port);
        if (inet_pton(AF_INET6, ip, &a->sin6_addr) != 1) return 2;
        peerlen = sizeof(*a);
    } else {
        struct sockaddr_in *a = (struct sockaddr_in *)&peer;
        a->sin_family = AF_INET; a->sin_port = htons(port);
        if (inet_pton(AF_INET, ip, &a->sin_addr) != 1) return 2;
        peerlen = sizeof(*a);
    }
    usrsctp_init(local_udp, NULL, debug_printf_stack);
    usrsctp_sysctl_set_sctp_blackhole(2);
    usrsctp_sysctl_set_sctp_no_csum_on_loopback(0);
    s = usrsctp_socket(peer.ss_family, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
    if (!s) { perror("usrsctp_socket"); goto out; }
    memset(&init, 0, sizeof(init));
    init.sinit_num_ostreams = 4; init.sinit_max_instreams = 4;
    init.sinit_max_attempts = 5; init.sinit_max_init_timeo = 4000;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INITMSG, &init, sizeof(init)) < 0) {
        perror("SCTP_INITMSG"); goto out;
    }
    memset(&enc, 0, sizeof(enc));
    enc.sue_address.ss_family = peer.ss_family;
    enc.sue_port = htons(remote_udp);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT, &enc, sizeof(enc)) < 0) {
        perror("SCTP_REMOTE_UDP_ENCAPS_PORT"); goto out;
    }
    if (usrsctp_connect(s, (struct sockaddr *)&peer, peerlen) < 0) {
        perror("usrsctp_connect"); goto out;
    }
    for (i = 0; i < COUNT; i++) {
        uint8_t msg[SIZE];
        struct sctp_sndinfo si;
        uint16_t sid = (uint16_t)(i % 4);
        uint16_t flags = i >= 4 ? 1 : 0;
        make_message(msg, 1, sid, (uint16_t)i, flags);
        memset(&si, 0, sizeof(si));
        si.snd_sid = sid; si.snd_flags = flags ? SCTP_UNORDERED : 0;
        si.snd_ppid = htonl(MAGIC); si.snd_context = i + 1;
        if (usrsctp_sendv(s, msg, sizeof(msg), NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) != SIZE) {
            perror("usrsctp_sendv"); goto out;
        }
    }
    for (i = 0; i < COUNT; i++) {
        uint8_t msg[128];
        struct sctp_rcvinfo ri;
        socklen_t ril = sizeof(ri);
        unsigned int it = SCTP_RECVV_RCVINFO;
        int mf = 0;
        ssize_t n;
        uint16_t v, seq, sid, flags;
        uint32_t magic;
        memset(&ri, 0, sizeof(ri));
        n = usrsctp_recvv(s, msg, sizeof(msg), NULL, NULL, &ri, &ril, &it, &mf);
        if (n != SIZE || !(mf & MSG_EOR) || it != SCTP_RECVV_RCVINFO) {
            fprintf(stderr, "incomplete SCTP message or missing receive info\n"); goto out;
        }
        memcpy(&magic, msg, 4);
        memcpy(&v, msg + 8, 2); seq = ntohs(v);
        if (seq >= COUNT) { fprintf(stderr, "invalid sequence\n"); goto out; }
        sid = (uint16_t)(seq % 4); flags = seq >= 4 ? 1 : 0;
        memcpy(&v, msg + 6, 2);
        if (ntohl(magic) != MAGIC || msg[4] != 1 || msg[5] != 2 ||
            ntohs(v) != sid || ri.rcv_sid != sid ||
            ((ri.rcv_flags & SCTP_UNORDERED) != 0) != (flags != 0) ||
            memcmp(msg + HEADER, "SCTPTEST", 8) != 0) {
            fprintf(stderr, "reply payload or stream metadata mismatch\n"); goto out;
        }
    }
    if (usrsctp_shutdown(s, SHUT_WR) < 0) { perror("shutdown"); goto out; }
    {
        uint8_t discard[64];
        if (usrsctp_recvv(s, discard, sizeof(discard), NULL, NULL, NULL, NULL, NULL, NULL) != 0) {
            fprintf(stderr, "expected orderly shutdown\n"); goto out;
        }
    }
    puts("PASS multistream: six messages across four streams; ordered/unordered metadata verified");
    rc = 0;
out:
    if (s) usrsctp_close(s);
    while (usrsctp_finish() != 0) sleep(1);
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
