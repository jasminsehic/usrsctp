#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/sctp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define PORT 9899
#define SIZE (64U * 1024U)
#define FRAG 4096U
#define MAGIC 0x53494441U
#define PPID 0x53494441U

struct assembly { uint8_t data[SIZE]; size_t used; int complete; };

static uint8_t pattern(size_t n, unsigned int sid)
{ return (uint8_t)((n * 31U + 7U + sid * 13U) & 0xffU); }

static int valid_message(const uint8_t *p, unsigned int sid)
{
    uint32_t magic; uint16_t stream; size_t i;
    memcpy(&magic, p, 4); memcpy(&stream, p + 6, 2);
    if (ntohl(magic) != MAGIC || p[4] != 1 || p[5] != 1 ||
        ntohs(stream) != sid || memcmp(p + 12, "LINUX-IDATA", 11) != 0) return 0;
    for (i = 32; i < SIZE; i++) if (p[i] != pattern(i, sid)) return 0;
    return 1;
}

static int echo_record(int fd, uint16_t sid, uint8_t *data, size_t length)
{
    char control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
    struct iovec iov; struct msghdr msg; struct cmsghdr *cm;
    struct sctp_sndinfo *si;
    memset(&msg, 0, sizeof(msg)); memset(control, 0, sizeof(control));
    iov.iov_base = data; iov.iov_len = length;
    msg.msg_iov = &iov; msg.msg_iovlen = 1;
    msg.msg_control = control; msg.msg_controllen = sizeof(control);
    cm = CMSG_FIRSTHDR(&msg); cm->cmsg_level = IPPROTO_SCTP;
    cm->cmsg_type = SCTP_SNDINFO; cm->cmsg_len = CMSG_LEN(sizeof(*si));
    si = (struct sctp_sndinfo *)CMSG_DATA(cm); memset(si, 0, sizeof(*si));
    si->snd_sid = sid; si->snd_ppid = htonl(PPID);
    if (sendmsg(fd, &msg, 0) != (ssize_t)length) { perror("kernel sendmsg echo"); return -1; }
    return 0;
}

int main(int argc, char **argv)
{
    int listener = -1, peer = -1, on = 1, interleave = 2, partial = (int)FRAG;
    struct sockaddr_in local; struct timeval timeout = {45, 0};
    struct sctp_assoc_value opt; struct sctp_event event;
    struct assembly large[2]; int progress = 0, result = 1;
    unsigned int count;
    if (argc > 3 || (argc > 2 && strcmp(argv[2], "single") != 0 && strcmp(argv[2], "interleaved") != 0)) { fprintf(stderr, "usage: %s [sctp-port [single|interleaved]]\n", argv[0]); return 2; }
    count = argc > 2 && strcmp(argv[2], "single") == 0 ? 1U : 2U;
    memset(large, 0, sizeof(large));
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
    if (listener < 0) { perror("kernel SCTP socket"); goto out; }
    (void)setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_RECVRCVINFO, &on, sizeof(on)) < 0 ||
        setsockopt(listener, IPPROTO_SCTP, SCTP_FRAGMENT_INTERLEAVE, &interleave, sizeof(interleave)) < 0 ||
        setsockopt(listener, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT, &partial, sizeof(partial)) < 0) {
        perror("SCTP receive options"); goto out;
    }
    memset(&opt, 0, sizeof(opt)); opt.assoc_id = SCTP_FUTURE_ASSOC; opt.assoc_value = 1;
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_INTERLEAVING_SUPPORTED, &opt, sizeof(opt)) < 0) {
        perror("SCTP_INTERLEAVING_SUPPORTED"); goto out;
    }
    memset(&event, 0, sizeof(event)); event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE; event.se_on = 1;
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("SCTP_EVENT"); goto out;
    }
    memset(&local, 0, sizeof(local)); local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons(argc > 1 ? (uint16_t)strtoul(argv[1], NULL, 10) : PORT);
    if (bind(listener, (struct sockaddr *)&local, sizeof(local)) < 0 || listen(listener, 1) < 0) {
        perror("bind/listen"); goto out;
    }
    puts("READY native Linux SCTP listener with I-DATA enabled"); fflush(stdout);
    {
        struct pollfd pfd;
        int ready;
        pfd.fd = listener; pfd.events = POLLIN; pfd.revents = 0;
        ready = poll(&pfd, 1, 15000);
        if (ready <= 0) { if (ready == 0) errno = ETIMEDOUT; perror("poll for SCTP association"); goto out; }
    }
    peer = accept(listener, NULL, NULL);
    if (peer < 0) { perror("accept"); goto out; }
    if (setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        perror("SO_RCVTIMEO"); goto out;
    }
    fprintf(stderr, "accepted association; waiting for progress and %s I-DATA message(s)\n", count == 1 ? "one 64 KiB" : "two 64 KiB");
    while (!progress || !large[0].complete || (count > 1 && !large[1].complete)) {
        uint8_t buf[FRAG]; char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov; struct msghdr msg; struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL; ssize_t n;
        memset(&msg, 0, sizeof(msg)); memset(control, 0, sizeof(control));
        iov.iov_base = buf; iov.iov_len = sizeof(buf);
        msg.msg_iov = &iov; msg.msg_iovlen = 1;
        msg.msg_control = control; msg.msg_controllen = sizeof(control);
        n = recvmsg(peer, &msg, 0);
        if (n < 0) { if (errno == EINTR) continue; perror("kernel recvmsg (timeout expected on failure)"); goto out; }
        if (msg.msg_flags & MSG_NOTIFICATION) {
            union sctp_notification *sn = (union sctp_notification *)buf;
            if ((size_t)n >= sizeof(struct sctp_assoc_change) &&
                sn->sn_header.sn_type == SCTP_ASSOC_CHANGE) {
                fprintf(stderr, "kernel association notification state=%u error=%u\n",
                        sn->sn_assoc_change.sac_state, sn->sn_assoc_change.sac_error);
            } else {
                fprintf(stderr, "kernel SCTP notification type=%u length=%ld\n",
                        sn->sn_header.sn_type, (long)n);
            }
            continue;
        }
        for (cm = CMSG_FIRSTHDR(&msg); cm; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) { ri = (struct sctp_rcvinfo *)CMSG_DATA(cm); break; }
        }
        if (!ri) { fprintf(stderr, "SCTP_RCVINFO missing\n"); goto out; }
        fprintf(stderr, "kernel receive fragment sid=%u length=%ld eor=%d tsn=%u cumtsn=%u ppid_field=0x%x context=0x%x\n",
                ri->rcv_sid, (long)n, (msg.msg_flags & MSG_EOR) != 0,
                ri->rcv_tsn, ri->rcv_cumtsn, ntohl(ri->rcv_ppid), ri->rcv_context);
        if (ri->rcv_sid == 1) {
            if (progress || !(msg.msg_flags & MSG_EOR) || n != 20 ||
                ri->rcv_ppid != htonl(PPID) || memcmp(buf + 12, "PROGRESS", 8) != 0) {
                fprintf(stderr, "invalid progress record\n"); goto out;
            }
            if (echo_record(peer, 1, buf, (size_t)n) < 0) goto out;
            progress = 1; fprintf(stderr, "received and echoed progress record\n"); continue;
        }
        {
            int k = ri->rcv_sid == 2 ? 0 : ri->rcv_sid == 3 ? 1 : -1;
            if (k < 0 || large[k].complete || large[k].used + (size_t)n > SIZE) {
                fprintf(stderr, "unexpected/oversized fragment stream=%u length=%ld\n", ri->rcv_sid, (long)n); goto out;
            }
            /* PPID is present in the B fragment; non-B I-DATA uses this field for FSN. */
            if (large[k].used == 0 && ri->rcv_ppid != htonl(PPID)) {
                fprintf(stderr, "unexpected PPID in beginning fragment stream=%u value=0x%x\n",
                        ri->rcv_sid, ntohl(ri->rcv_ppid)); goto out;
            }
            memcpy(large[k].data + large[k].used, buf, (size_t)n);
            large[k].used += (size_t)n;
            if (msg.msg_flags & MSG_EOR) {
                large[k].complete = 1;
                if (large[k].used != SIZE || !valid_message(large[k].data, ri->rcv_sid)) {
                    fprintf(stderr, "payload validation failed stream=%u bytes=%lu\n",
                            ri->rcv_sid, (unsigned long)large[k].used); goto out;
                }
                if (echo_record(peer, ri->rcv_sid, large[k].data, large[k].used) < 0) goto out;
                fprintf(stderr, "PASS kernel reassembled and echoed stream=%u bytes=%lu\n",
                        ri->rcv_sid, (unsigned long)large[k].used);
            }
        }
    }
    puts("PASS Linux kernel delivered and echoed both I-DATA messages");
    result = 0;
out:
    if (peer >= 0) close(peer);
    if (listener >= 0) close(listener);
    return result;
}
