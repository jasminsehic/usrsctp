#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <usrsctp.h>

#define SCTP_PORT 9899
#define LOCAL_UDP 9900
#define REMOTE_UDP 9899
#define MAGIC 0x53494441U
#define PPID 0x53494441U
#define SIZE (64U * 1024U)
#define FRAG 4096U
#define STREAM_A 2
#define STREAM_B 3
#define CONTEXT 0x51da7a01U

static uint8_t pattern(size_t n, unsigned int sid)
{
    return (uint8_t)((n * 31U + 7U + sid * 13U) & 0xffU);
}

static void make_message(uint8_t *p, unsigned int sid, uint8_t type)
{
    uint32_t magic = htonl(MAGIC);
    uint16_t stream = htons((uint16_t)sid);
    size_t i;
    memset(p, 0, SIZE);
    memcpy(p, &magic, 4);
    p[4] = 1;
    p[5] = type;
    memcpy(p + 6, &stream, 2);
    memcpy(p + 12, "LINUX-IDATA", 11);
    for (i = 32; i < SIZE; i++) p[i] = pattern(i, sid);
}

static int valid_message(const uint8_t *p, unsigned int sid)
{
    uint32_t magic;
    uint16_t stream;
    size_t i;
    memcpy(&magic, p, 4);
    memcpy(&stream, p + 6, 2);
    if (ntohl(magic) != MAGIC || p[4] != 1 || p[5] != 2 ||
        ntohs(stream) != sid || memcmp(p + 12, "LINUX-IDATA", 11) != 0) return 0;
    for (i = 32; i < SIZE; i++) if (p[i] != pattern(i, sid)) return 0;
    return 1;
}

static int receive_echoes(struct socket *s, unsigned int count)
{
    uint8_t *data[2] = {malloc(SIZE), malloc(SIZE)};
    size_t used[2] = {0, 0};
    int done[2] = {0, 0}, progress = 0, up = 0;
    const unsigned int streams[2] = {STREAM_A, STREAM_B};
    struct timespec start, now, delay = {0, 100000000L};
    if (!data[0] || !data[1]) { perror("malloc"); goto fail; }
    clock_gettime(CLOCK_MONOTONIC, &start);
    while (!progress || !done[0] || (count > 1 && !done[1])) {
        uint8_t buf[FRAG];
        struct sctp_rcvinfo ri;
        socklen_t ilen = sizeof(ri);
        unsigned int itype = SCTP_RECVV_RCVINFO;
        int flags = 0;
        ssize_t n;
        memset(&ri, 0, sizeof(ri));
        n = usrsctp_recvv(s, buf, sizeof(buf), NULL, NULL, &ri, &ilen, &itype, &flags);
        if (n < 0) {
            if (errno != EWOULDBLOCK && errno != EAGAIN && errno != EINTR) {
                perror("usrsctp_recvv"); goto fail;
            }
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (now.tv_sec - start.tv_sec >= 55) {
                fprintf(stderr, "TIMEOUT waiting for kernel echo progress=%d complete=%d/%d bytes=%lu/%lu\n",
                        progress, done[0], done[1], (unsigned long)used[0], (unsigned long)used[1]);
                goto fail;
            }
            nanosleep(&delay, NULL);
            continue;
        }
        if (flags & MSG_NOTIFICATION) {
            union sctp_notification *sn = (union sctp_notification *)buf;
            if ((size_t)n >= sizeof(struct sctp_assoc_change) &&
                sn->sn_header.sn_type == SCTP_ASSOC_CHANGE) {
                fprintf(stderr, "association state=%u error=%u\n",
                        sn->sn_assoc_change.sac_state, sn->sn_assoc_change.sac_error);
                if (sn->sn_assoc_change.sac_state == SCTP_COMM_UP) up = 1;
            } else {
                fprintf(stderr, "notification type=%u length=%ld\n",
                        sn->sn_header.sn_type, (long)n);
            }
            continue;
        }
        if (!up || itype != SCTP_RECVV_RCVINFO || ri.rcv_context != CONTEXT ||
            ri.rcv_ppid != htonl(PPID)) {
            fprintf(stderr, "unexpected receive metadata up=%d type=%u context=0x%x ppid=0x%x\n",
                    up, itype, ri.rcv_context, ntohl(ri.rcv_ppid));
            goto fail;
        }
        if (ri.rcv_sid == 1) {
            if (progress || !(flags & MSG_EOR) || n != 20 ||
                memcmp(buf + 12, "PROGRESS", 8) != 0) goto fail;
            progress = 1;
            puts("received progress echo");
            continue;
        }
        fprintf(stderr, "usrsctp receive fragment sid=%u length=%ld eor=%d tsn=%u cumtsn=%u ppid=0x%x context=0x%x\n",
                ri.rcv_sid, (long)n, (flags & MSG_EOR) != 0, ri.rcv_tsn,
                ri.rcv_cumtsn, ntohl(ri.rcv_ppid), ri.rcv_context);
        {
            int k = ri.rcv_sid == streams[0] ? 0 : (count > 1 && ri.rcv_sid == streams[1] ? 1 : -1);
            if (k < 0 || done[k] || used[k] + (size_t)n > SIZE) goto fail;
            memcpy(data[k] + used[k], buf, (size_t)n);
            used[k] += (size_t)n;
            if (flags & MSG_EOR) {
                done[k] = 1;
                if (used[k] != SIZE || !valid_message(data[k], streams[k])) {
                    fprintf(stderr, "invalid echo stream=%u bytes=%lu\n",
                            streams[k], (unsigned long)used[k]);
                    goto fail;
                }
                printf("PASS echoed I-DATA stream=%u bytes=%lu\n",
                       streams[k], (unsigned long)used[k]);
            }
        }
    }
    free(data[0]); free(data[1]);
    return 0;
fail:
    free(data[0]); free(data[1]);
    return -1;
}

int main(int argc, char **argv)
{
    const char *ip = argc > 1 ? argv[1] : "127.0.0.1";
    uint16_t sport = argc > 2 ? (uint16_t)strtoul(argv[2], NULL, 10) : SCTP_PORT;
    uint16_t local_udp = argc > 3 ? (uint16_t)strtoul(argv[3], NULL, 10) : LOCAL_UDP;
    uint16_t remote_udp = argc > 4 ? (uint16_t)strtoul(argv[4], NULL, 10) : REMOTE_UDP;
    int single = argc > 5 && strcmp(argv[5], "single") == 0;
    struct sockaddr_in peer;
    struct socket *s = NULL;
    struct sctp_initmsg init;
    struct sctp_udpencaps enc;
    struct sctp_assoc_value opt;
    struct sctp_event event;
    uint32_t explicit_eor = 1;
    uint8_t progress[20], *messages[2] = {NULL, NULL};
    const unsigned int streams[2] = {STREAM_A, STREAM_B};
    size_t offset;
    unsigned int i;
    int rc = 1;

    if (argc > 6 || (argc > 5 && strcmp(argv[5], "single") != 0 && strcmp(argv[5], "interleaved") != 0) || !sport || !local_udp || !remote_udp) {
        fprintf(stderr, "usage: %s [peer-ip [sctp-port [local-udp [remote-udp [single|interleaved]]]]\n", argv[0]);
        return 2;
    }
    memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET; peer.sin_port = htons(sport);
    if (inet_pton(AF_INET, ip, &peer.sin_addr) != 1) return 2;
    usrsctp_init(local_udp, NULL, NULL);
    s = usrsctp_socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
    if (!s) { perror("usrsctp_socket"); goto out; }

    memset(&init, 0, sizeof(init));
    init.sinit_num_ostreams = 4; init.sinit_max_instreams = 16;
    init.sinit_max_attempts = 5; init.sinit_max_init_timeo = 4000;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INITMSG, &init, sizeof(init)) < 0) goto sockerr;
    memset(&opt, 0, sizeof(opt)); opt.assoc_id = SCTP_FUTURE_ASSOC; opt.assoc_value = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INTERLEAVING_SUPPORTED, &opt, sizeof(opt)) < 0) goto sockerr;
    opt.assoc_value = SCTP_SS_ROUND_ROBIN_PACKET;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PLUGGABLE_SS, &opt, sizeof(opt)) < 0) goto sockerr;
    opt.assoc_value = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_MAX_BURST, &opt, sizeof(opt)) < 0) goto sockerr;
    {
        int interleave = 2, partial = (int)FRAG, on = 1;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_FRAGMENT_INTERLEAVE, &interleave, sizeof(interleave)) < 0 ||
            usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT, &partial, sizeof(partial)) < 0 ||
            usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_RECVRCVINFO, &on, sizeof(on)) < 0) goto sockerr;
    }
    memset(&opt, 0, sizeof(opt)); opt.assoc_id = SCTP_FUTURE_ASSOC; opt.assoc_value = CONTEXT;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_CONTEXT, &opt, sizeof(opt)) < 0) goto sockerr;
    memset(&event, 0, sizeof(event)); event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE; event.se_on = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) goto sockerr;
    memset(&enc, 0, sizeof(enc)); enc.sue_address.ss_family = AF_INET; enc.sue_port = htons(remote_udp);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT, &enc, sizeof(enc)) < 0) goto sockerr;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EXPLICIT_EOR, &explicit_eor, sizeof(explicit_eor)) < 0) goto sockerr;
    if (usrsctp_connect(s, (struct sockaddr *)&peer, sizeof(peer)) < 0) goto sockerr;
    if (usrsctp_set_non_blocking(s, 1) < 0) goto sockerr;

    memset(progress, 0, sizeof(progress));
    { uint32_t magic = htonl(MAGIC); memcpy(progress, &magic, 4); progress[4] = 1; progress[5] = 1; memcpy(progress + 12, "PROGRESS", 8); }
    {
        struct sctp_sndinfo si; memset(&si, 0, sizeof(si));
        si.snd_sid = 1; si.snd_flags = SCTP_EOR; si.snd_ppid = htonl(PPID);
        if (usrsctp_sendv(s, progress, sizeof(progress), NULL, 0, &si, sizeof(si), SCTP_SENDV_SNDINFO, 0) != (ssize_t)sizeof(progress)) goto sockerr;
    }
    for (i = 0; i < (single ? 1U : 2U); i++) {
        messages[i] = malloc(SIZE);
        if (!messages[i]) { perror("malloc"); goto out; }
        make_message(messages[i], streams[i], 1);
    }
    for (offset = 0; offset < SIZE; offset += FRAG) {
        for (i = 0; i < (single ? 1U : 2U); i++) {
            struct sctp_sndinfo si; memset(&si, 0, sizeof(si));
            si.snd_sid = streams[i]; si.snd_ppid = htonl(PPID);
            if (offset + FRAG == SIZE) si.snd_flags = SCTP_EOR;
            if (usrsctp_sendv(s, messages[i] + offset, FRAG, NULL, 0, &si, sizeof(si), SCTP_SENDV_SNDINFO, 0) != (ssize_t)FRAG) goto sockerr;
        }
    }
    fprintf(stderr, "queued %s I-DATA workload as 4096-byte partial sends; final fragment only carries EOR\n", single ? "single-message" : "two-stream interleaved");
    if (receive_echoes(s, single ? 1U : 2U) < 0) goto out;
    puts(single ? "PASS Linux kernel reassembled and echoed the fragmented I-DATA message" : "PASS Linux kernel reassembled and echoed both interleaved I-DATA messages");
    rc = 0;
    goto out;

sockerr:
    perror("usrsctp SCTP setup/send");
out:
    free(messages[0]); free(messages[1]);
    if (s) usrsctp_close(s);
    for (i = 0; i < 50 && usrsctp_finish() != 0; i++) {
        struct timespec d = {0, 100000000L}; nanosleep(&d, NULL);
    }
    return rc;
}
