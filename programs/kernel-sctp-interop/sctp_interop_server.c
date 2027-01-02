/* SPDX-License-Identifier: BSD-3-Clause
 *
 * Native kernel SCTP peer for the userspace interoperability tests.
 *
 * Usage: sctp_interop_server --ip4|--ip6 sctp-port remote-udp-port
 */

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <poll.h>
#include <signal.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/sctp.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#define REQUEST_BUFFER_SIZE 4096

static int
parse_port(const char *text, uint16_t *port)
{
    char *end = NULL;
    long value = strtol(text, &end, 10);

    if ((end == text) || (*end != '\0') || (value < 1) || (value > 65535)) {
        return (-1);
    }
    *port = (uint16_t)value;
    return (0);
}

static int
set_receive_timeout(int fd)
{
    struct timeval timeout;

    timeout.tv_sec = 10;
    timeout.tv_usec = 0;
    return (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO,
                       &timeout, sizeof(timeout)));
}

#if defined(__FreeBSD__)
static int
set_remote_encapsulation(int fd, int family, uint16_t remote_udp_port,
                        int wildcard)
{
    struct sctp_udpencaps encapsulation;

    memset(&encapsulation, 0, sizeof(encapsulation));
    encapsulation.sue_assoc_id = 0;
    encapsulation.sue_port = htons(remote_udp_port);

    if (family == AF_INET) {
        struct sockaddr_in *address;

        address = (struct sockaddr_in *)&encapsulation.sue_address;
#if defined(__FreeBSD__)
        address->sin_len = sizeof(*address);
#endif
        address->sin_family = AF_INET;
        address->sin_addr.s_addr = htonl(wildcard ? INADDR_ANY : INADDR_LOOPBACK);
    } else {
        struct sockaddr_in6 *address;

        address = (struct sockaddr_in6 *)&encapsulation.sue_address;
#if defined(__FreeBSD__)
        address->sin6_len = sizeof(*address);
#endif
        address->sin6_family = AF_INET6;
        address->sin6_addr = wildcard ? in6addr_any : in6addr_loopback;
    }

    return (setsockopt(fd, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                       &encapsulation, sizeof(encapsulation)));
}
#endif

static int
send_all(int fd, const char *buffer, size_t length)
{
    size_t offset = 0;

    while (offset < length) {
        ssize_t sent = send(fd, buffer + offset, length - offset, 0);

        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            return (-1);
        }
        if (sent == 0) {
            return (-1);
        }
        offset += (size_t)sent;
    }
    return (0);
}

static int
serve(int family, uint16_t sctp_port, uint16_t remote_udp_port)
{
    int listener = -1;
    int connection = -1;
    int result = 1;
    int reuse = 1;
    char request[REQUEST_BUFFER_SIZE];
    size_t request_length = 0;
    static const char response_body[] = "native kernel SCTP\n";
    char response[256];
    int response_length;

    listener = socket(family, SOCK_STREAM, IPPROTO_SCTP);
    if (listener < 0) {
        perror("kernel SCTP socket");
        goto out;
    }
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR,
                   &reuse, sizeof(reuse)) < 0) {
        perror("SO_REUSEADDR");
        goto out;
    }
    if (set_receive_timeout(listener) < 0) {
        perror("listener receive timeout");
        goto out;
    }
#if defined(__FreeBSD__)
    if (set_remote_encapsulation(listener, family, remote_udp_port, 1) < 0) {
        perror("listener SCTP_REMOTE_UDP_ENCAPS_PORT");
        goto out;
    }
#endif

    if (family == AF_INET) {
        struct sockaddr_in local;

        memset(&local, 0, sizeof(local));
#if defined(__FreeBSD__)
        local.sin_len = sizeof(local);
#endif
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        local.sin_port = htons(sctp_port);
        if (bind(listener, (struct sockaddr *)&local, sizeof(local)) < 0) {
            perror("IPv4 SCTP bind");
            goto out;
        }
    } else {
        struct sockaddr_in6 local;
        int v6only = 1;

        memset(&local, 0, sizeof(local));
#if defined(__FreeBSD__)
        local.sin6_len = sizeof(local);
#endif
        local.sin6_family = AF_INET6;
        local.sin6_addr = in6addr_loopback;
        local.sin6_port = htons(sctp_port);
        if (setsockopt(listener, IPPROTO_IPV6, IPV6_V6ONLY,
                       &v6only, sizeof(v6only)) < 0) {
            perror("IPV6_V6ONLY");
            goto out;
        }
        if (bind(listener, (struct sockaddr *)&local, sizeof(local)) < 0) {
            perror("IPv6 SCTP bind");
            goto out;
        }
    }

    if (listen(listener, 1) < 0) {
        perror("SCTP listen");
        goto out;
    }

    printf("READY family=%s sctp_port=%u remote_udp_port=%u\n",
           family == AF_INET ? "IPv4" : "IPv6",
           (unsigned int)sctp_port, (unsigned int)remote_udp_port);
    fflush(stdout);

    connection = accept(listener, NULL, NULL);
    if (connection < 0) {
        perror("SCTP accept");
        goto out;
    }
    if (set_receive_timeout(connection) < 0) {
        perror("accepted socket receive timeout");
        goto out;
    }
#if defined(__FreeBSD__)
    if (set_remote_encapsulation(connection, family, remote_udp_port, 0) < 0) {
        perror("accepted socket SCTP_REMOTE_UDP_ENCAPS_PORT");
        goto out;
    }
#endif

    memset(request, 0, sizeof(request));
    while (request_length < sizeof(request) - 1) {
        ssize_t received;

        received = recv(connection, request + request_length,
                        sizeof(request) - request_length - 1, 0);
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("receive SCTP request");
            goto out;
        }
        if (received == 0) {
            fprintf(stderr, "Peer closed before completing its request\n");
            goto out;
        }
        request_length += (size_t)received;
        request[request_length] = '\0';
        if (strstr(request, "\r\n\r\n") != NULL) {
            break;
        }
    }

    if (strncmp(request, "GET / HTTP/1.0\r\n", 15) != 0 ||
        strstr(request, "\r\n\r\n") == NULL) {
        fprintf(stderr, "Unexpected or incomplete application request: %s\n",
                request);
        goto out;
    }
    printf("Received complete HTTP-like request (%lu bytes)\n",
           (unsigned long)request_length);

    response_length = snprintf(
        response, sizeof(response),
        "HTTP/1.0 200 OK\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: %lu\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        (unsigned long)(sizeof(response_body) - 1), response_body);
    if (response_length < 0 ||
        (size_t)response_length >= sizeof(response) ||
        send_all(connection, response, (size_t)response_length) < 0) {
        perror("send SCTP response");
        goto out;
    }

    if (shutdown(connection, SHUT_WR) < 0) {
        perror("SCTP shutdown");
        goto out;
    }
    for (;;) {
        char discard[256];
        ssize_t received = recv(connection, discard, sizeof(discard), 0);

        if (received == 0) {
            break;
        }
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
#if defined(__linux__)
            /*
             * Linux reports ENOTCONN after the peer completes the SCTP
             * shutdown handshake, whereas FreeBSD reports orderly EOF.
             */
            if (errno == ENOTCONN) {
                break;
            }
#endif
            perror("wait for peer SCTP shutdown");
            goto out;
        }
    }

    puts("Native kernel SCTP exchange completed.");
    result = 0;

out:
    if (connection >= 0) {
        close(connection);
    }
    if (listener >= 0) {
        close(listener);
    }
    return (result);
}

/* -------------------------------------------------------------------------
 * Feature-specific SCTP protocol helpers and native-kernel tests.
 * ------------------------------------------------------------------------- */

#define FEATURE_ORDERED_COUNT 8
#define FEATURE_UNORDERED_COUNT 4
#define FEATURE_COUNT (FEATURE_ORDERED_COUNT + FEATURE_UNORDERED_COUNT)
#define FEATURE_MAGIC 0x53544350U
#define FEATURE_SIZE 20
#define SERVER_CONTEXT 0x2468ace0U
#define LARGE_SIZE (64U * 1024U)
#define LARGE_COUNT 2
#define LARGE_STREAM_0 2
#define LARGE_STREAM_1 3
#define LARGE_SEQUENCE_0 12
#define LARGE_SEQUENCE_1 13
#define PARTIAL_DELIVERY_POINT 4096
#define FEATURE_PROGRESS_STREAM 1
#define FEATURE_PROGRESS_SEQUENCE 14
#define FEATURE_ADDED_STREAM_SEQUENCE 15
#define FEATURE_PR_TTL_PPID 0x50525431U
#define FEATURE_PR_FOLLOWUP_PPID 0x50524631U
#define FEATURE_PR_STREAM 1
#define FEATURE_PR_FOLLOWUP_SEQUENCE 101
#define FEATURE_ADDED_STREAM 4
#define FEATURE_RESET_SERVER_STREAM 2
#define FEATURE_RESET_CLIENT_STREAM 3


static uint16_t
feature_large_stream(unsigned int index)
{
    return index == 0 ? LARGE_STREAM_0 : LARGE_STREAM_1;
}

static uint16_t
feature_large_sequence(unsigned int index)
{
    return index == 0 ? LARGE_SEQUENCE_0 : LARGE_SEQUENCE_1;
}

static uint8_t
feature_large_body_byte(size_t offset, uint16_t sequence)
{
    return (uint8_t)((offset * 31U + 7U + sequence * 13U) & 0xffU);
}

static int
feature_validate_large(const uint8_t *data, uint8_t type, unsigned int index)
{
    uint32_t magic;
    uint16_t value;
    uint16_t sequence = feature_large_sequence(index);
    size_t i;

    memcpy(&magic, data, 4);
    if (ntohl(magic) != FEATURE_MAGIC || data[4] != 1 || data[5] != type ||
        memcmp(data + 12, "SCTPTEST", 8) != 0) {
        fprintf(stderr, "I-DATA payload header mismatch stream=%u magic=0x%08x version=%u type=%u\\n",
                feature_large_stream(index), ntohl(magic), data[4], data[5]);
        return (-1);
    }
    memcpy(&value, data + 6, 2);
    if (ntohs(value) != feature_large_stream(index)) {
        fprintf(stderr, "I-DATA payload stream mismatch expected=%u actual=%u\\n",
                feature_large_stream(index), ntohs(value));
        return (-1);
    }
    memcpy(&value, data + 8, 2);
    if (ntohs(value) != sequence) {
        fprintf(stderr, "I-DATA payload sequence mismatch stream=%u expected=%u actual=%u\\n",
                feature_large_stream(index), sequence, ntohs(value));
        return (-1);
    }
    memcpy(&value, data + 10, 2);
    if (ntohs(value) != 0) {
        fprintf(stderr, "I-DATA payload flags mismatch stream=%u actual=0x%x\\n",
                feature_large_stream(index), ntohs(value));
        return (-1);
    }
    for (i = FEATURE_SIZE; i < LARGE_SIZE; i++) {
        uint8_t expected = feature_large_body_byte(i, sequence);
        if (data[i] != expected) {
            fprintf(stderr, "I-DATA payload body mismatch stream=%u offset=%lu expected=0x%02x actual=0x%02x\\n",
                    feature_large_stream(index), (unsigned long)i,
                    expected, data[i]);
            return (-1);
        }
    }
    return (0);
}

static int
feature_receive_large_pair(int fd, uint8_t *data[LARGE_COUNT], int interleaving_policy)
{
    size_t offsets[LARGE_COUNT] = {0, 0};
    unsigned int fragments[LARGE_COUNT] = {0, 0};
    int seen[LARGE_COUNT] = {0, 0};
    int complete[LARGE_COUNT] = {0, 0};
    int interleaved = 0;
    int progress_seen = 0;
    unsigned int total_fragments = 0;

    while (!complete[0] || !complete[1] || (interleaving_policy <= 0 && !progress_seen)) {
        uint8_t chunk[PARTIAL_DELIVERY_POINT];
        char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL;
        ssize_t length;
        int index;

        memset(&msg, 0, sizeof(msg));
        memset(control, 0, sizeof(control));
        iov.iov_base = chunk;
        iov.iov_len = sizeof(chunk);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        length = recvmsg(fd, &msg, 0);
        if (length < 0) {
            if (errno == EINTR) continue;
            perror("feature recvmsg I-DATA");
            return (-1);
        }
        if (length == 0) {
            fprintf(stderr, "EOF during I-DATA message pair\n");
            return (-1);
        }
        for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
                ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
                break;
            }
        }
        if (ri == NULL) {
            fprintf(stderr, "I-DATA kernel receive metadata missing\n");
            return (-1);
        }
        if (length == FEATURE_SIZE) {
            uint32_t magic;
            uint16_t value, sequence;
            char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
            struct iovec siov;
            struct msghdr smsg;
            struct cmsghdr *scm;
            struct sctp_sndinfo *snd;
            memcpy(&magic, chunk, 4);
            memcpy(&value, chunk + 8, 2);
            sequence = ntohs(value);
            if (progress_seen || !(msg.msg_flags & MSG_EOR) ||
                ri->rcv_sid != FEATURE_PROGRESS_STREAM ||
                ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
                ri->rcv_context != SERVER_CONTEXT || (ri->rcv_flags & SCTP_UNORDERED) ||
                ntohl(magic) != FEATURE_MAGIC || chunk[4] != 1 || chunk[5] != 1 ||
                sequence != FEATURE_PROGRESS_SEQUENCE ||
                memcmp(chunk + 12, "SCTPTEST", 8) != 0) {
                fprintf(stderr, "cross-stream progress request validation failed\n");
                return (-1);
            }
            chunk[5] = 2;
            memset(&smsg, 0, sizeof(smsg));
            memset(send_control, 0, sizeof(send_control));
            siov.iov_base = chunk;
            siov.iov_len = (size_t)length;
            smsg.msg_iov = &siov;
            smsg.msg_iovlen = 1;
            smsg.msg_control = send_control;
            smsg.msg_controllen = sizeof(send_control);
            scm = CMSG_FIRSTHDR(&smsg);
            scm->cmsg_level = IPPROTO_SCTP;
            scm->cmsg_type = SCTP_SNDINFO;
            scm->cmsg_len = CMSG_LEN(sizeof(*snd));
            snd = (struct sctp_sndinfo *)CMSG_DATA(scm);
            memset(snd, 0, sizeof(*snd));
            snd->snd_sid = FEATURE_PROGRESS_STREAM;
            snd->snd_ppid = htonl(FEATURE_MAGIC);
            if (sendmsg(fd, &smsg, 0) != length) {
                perror("kernel cross-stream progress response");
                return (-1);
            }
            progress_seen = 1;
            continue;
        }
        if (ri->rcv_sid == LARGE_STREAM_0) index = 0;
        else if (ri->rcv_sid == LARGE_STREAM_1) index = 1;
        else {
            fprintf(stderr, "unexpected I-DATA stream %u\n", ri->rcv_sid);
            return (-1);
        }
        /*
         * PPID is carried only by the beginning I-DATA fragment. Subsequent
         * fragments use the same field for FSN, so only validate PPID before
         * the first fragment has been received for this stream's message.
         */
        if ((fragments[index] == 0 && ri->rcv_ppid != htonl(FEATURE_MAGIC)) ||
            ri->rcv_context != SERVER_CONTEXT || (ri->rcv_flags & SCTP_UNORDERED)) {
            fprintf(stderr, "I-DATA kernel receive metadata mismatch\n");
            return (-1);
        }
        if (complete[index] || offsets[index] + (size_t)length > LARGE_SIZE) {
            fprintf(stderr, "duplicate or oversized I-DATA fragment\n");
            return (-1);
        }
        memcpy(data[index] + offsets[index], chunk, (size_t)length);
        offsets[index] += (size_t)length;
        fragments[index]++;
        total_fragments++;
        seen[index] = 1;
        if (seen[0] && seen[1] && !complete[0] && !complete[1]) interleaved = 1;
        if (msg.msg_flags & MSG_EOR) {
            complete[index] = 1;
            if (offsets[index] != LARGE_SIZE) {
                fprintf(stderr, "I-DATA message ended at the wrong length\n");
                return (-1);
            }
        } else if (offsets[index] == LARGE_SIZE) {
            fprintf(stderr, "I-DATA message reached expected length without MSG_EOR\n");
            return (-1);
        }
    }
    {
        int valid0 = feature_validate_large(data[0], 1, 0);
        int valid1 = feature_validate_large(data[1], 1, 1);
        if ((interleaving_policy > 0 && !interleaved) ||
            (interleaving_policy < 0 && interleaved) ||
            !progress_seen || valid0 != 0 || valid1 != 0) {
            fprintf(stderr, "kernel I-DATA validation: interleaved=%d progress=%d "
                    "seen=%d/%d complete=%d/%d offsets=%lu/%lu fragments=%u/%u "
                    "valid=%d/%d\n",
                    interleaved, progress_seen, seen[0], seen[1],
                    complete[0], complete[1], (unsigned long)offsets[0],
                    (unsigned long)offsets[1], fragments[0], fragments[1],
                    valid0, valid1);
            return (-1);
        }
    }
    return ((int)total_fragments);
}

static int
feature_send_large_pair(int fd, int control_fd, uint8_t *data[LARGE_COUNT])
{
    unsigned int i;

    for (i = 0; i < LARGE_COUNT; i++) {
        char control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_sndinfo *snd;

        data[i][5] = 2;
        memset(&msg, 0, sizeof(msg));
        memset(control, 0, sizeof(control));
        iov.iov_base = data[i];
        iov.iov_len = LARGE_SIZE;
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        cm = CMSG_FIRSTHDR(&msg);
        cm->cmsg_level = IPPROTO_SCTP;
        cm->cmsg_type = SCTP_SNDINFO;
        cm->cmsg_len = CMSG_LEN(sizeof(*snd));
        snd = (struct sctp_sndinfo *)CMSG_DATA(cm);
        memset(snd, 0, sizeof(*snd));
        snd->snd_sid = feature_large_stream(i);
        snd->snd_ppid = htonl(FEATURE_MAGIC);
        if (sendmsg(fd, &msg, 0) != (ssize_t)LARGE_SIZE) {
            perror("feature sendmsg I-DATA");
            return (-1);
        }
        fprintf(stderr, "kernel queued I-DATA echo stream=%u bytes=%u\n",
                snd->snd_sid, (unsigned int)LARGE_SIZE);
        if (i == 0) {
            uint8_t ack[FEATURE_SIZE];
            struct sockaddr_storage source;
            socklen_t source_length = sizeof(source);
            uint32_t ack_magic;
            uint16_t ack_value;
            ssize_t ack_length;

            ack_length = recvfrom(control_fd, ack, sizeof(ack), 0,
                                  (struct sockaddr *)&source, &source_length);
            if (ack_length != FEATURE_SIZE) {
                if (ack_length < 0) perror("recvfrom I-DATA test-control acknowledgement");
                else fprintf(stderr, "client test-control acknowledgement has wrong length\n");
                return (-1);
            }
            memcpy(&ack_magic, ack, 4);
            memcpy(&ack_value, ack + 6, 2);
            if (ntohl(ack_magic) != FEATURE_MAGIC || ack[4] != 1 || ack[5] != 7 ||
                ntohs(ack_value) != FEATURE_PROGRESS_STREAM ||
                memcmp(ack + 12, "SCTPTEST", 8) != 0) {
                fprintf(stderr, "invalid I-DATA test-control acknowledgement\n");
                return (-1);
            }
            memcpy(&ack_value, ack + 8, 2);
            if (ntohs(ack_value) != 102) {
                fprintf(stderr, "I-DATA test-control acknowledgement sequence mismatch\n");
                return (-1);
            }
            fprintf(stderr, "kernel received test-control UDP acknowledgement; sending next I-DATA stream\n");
        }
    }
    return (0);
}

static int
feature_wait_for_added_stream(int fd)
{
    int notification_seen = 0;
    uint16_t inbound_streams = 4;
    uint16_t outbound_streams = 4;

    fprintf(stderr, "kernel waiting for stream-4 data after inbound=%u outbound=%u\n",
            inbound_streams, outbound_streams);
    for (;;) {
        uint8_t data[128];
        char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL;
        ssize_t length;

        memset(&msg, 0, sizeof(msg));
        memset(control, 0, sizeof(control));
        iov.iov_base = data;
        iov.iov_len = sizeof(data);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        length = recvmsg(fd, &msg, 0);
        if (length < 0) {
            if (errno == EINTR) continue;
            perror("kernel recvmsg stream change");
            return -1;
        }
        if (length == 0) {
            fprintf(stderr, "EOF before stream addition completed\n");
            return -1;
        }
        if (msg.msg_flags & MSG_NOTIFICATION) {
            union sctp_notification *notification =
                (union sctp_notification *)data;
            struct sctp_stream_change_event *change =
                &notification->sn_strchange_event;
            if (notification->sn_header.sn_type != SCTP_STREAM_CHANGE_EVENT ||
                (size_t)length < sizeof(*change)) {
                fprintf(stderr, "unexpected kernel stream-change notification: type=%u length=%ld\n",
                        (unsigned int)notification->sn_header.sn_type, (long)length);
                return -1;
            }
            if ((change->strchange_flags &
                 (SCTP_STREAM_CHANGE_DENIED | SCTP_STREAM_CHANGE_FAILED)) != 0) {
                fprintf(stderr, "kernel stream addition denied or failed: flags=0x%x\n",
                        change->strchange_flags);
                return -1;
            }
#if defined(__linux__)
            /* Linux reports per-event increments; FreeBSD reports totals. */
            if (change->strchange_instrms > 1 ||
                change->strchange_outstrms > 1 ||
                inbound_streams + change->strchange_instrms > 5 ||
                outbound_streams + change->strchange_outstrms > 5) {
                fprintf(stderr, "invalid Linux stream-addition increments: in=%u out=%u\n",
                        change->strchange_instrms, change->strchange_outstrms);
                return -1;
            }
            inbound_streams += change->strchange_instrms;
            outbound_streams += change->strchange_outstrms;
#else
            if (change->strchange_instrms < inbound_streams ||
                change->strchange_outstrms < outbound_streams ||
                change->strchange_instrms > 5 ||
                change->strchange_outstrms > 5) {
                fprintf(stderr, "invalid FreeBSD stream-addition totals: in=%u out=%u\n",
                        change->strchange_instrms, change->strchange_outstrms);
                return -1;
            }
            inbound_streams = change->strchange_instrms;
            outbound_streams = change->strchange_outstrms;
#endif
            notification_seen = 1;
            fprintf(stderr, "kernel stream-change progress: inbound=%u outbound=%u\n",
                    inbound_streams, outbound_streams);
            continue;
        }
        for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
                ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
                break;
            }
        }
        {
            uint32_t magic;
            uint16_t stream, sequence, flags;
            if (!notification_seen || inbound_streams != 5 ||
                outbound_streams != 5 || length != FEATURE_SIZE ||
                !(msg.msg_flags & MSG_EOR) || ri == NULL ||
                ri->rcv_sid != 4 || ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
                ri->rcv_context != SERVER_CONTEXT || (ri->rcv_flags & SCTP_UNORDERED)) {
                fprintf(stderr, "kernel new-stream message metadata invalid\n");
                return -1;
            }
            memcpy(&magic, data, 4);
            memcpy(&stream, data + 6, 2);
            memcpy(&sequence, data + 8, 2);
            memcpy(&flags, data + 10, 2);
            if (ntohl(magic) != FEATURE_MAGIC || data[4] != 1 || data[5] != 1 ||
                ntohs(stream) != 4 || ntohs(sequence) != FEATURE_ADDED_STREAM_SEQUENCE ||
                ntohs(flags) != 0) {
                fprintf(stderr, "kernel new-stream message payload invalid\n");
                return -1;
            }
        }
        data[5] = 2;
        {
            char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
            struct iovec siov;
            struct msghdr smsg;
            struct cmsghdr *scm;
            struct sctp_sndinfo *snd;
            memset(&smsg, 0, sizeof(smsg));
            memset(send_control, 0, sizeof(send_control));
            siov.iov_base = data;
            siov.iov_len = (size_t)length;
            smsg.msg_iov = &siov;
            smsg.msg_iovlen = 1;
            smsg.msg_control = send_control;
            smsg.msg_controllen = sizeof(send_control);
            scm = CMSG_FIRSTHDR(&smsg);
            scm->cmsg_level = IPPROTO_SCTP;
            scm->cmsg_type = SCTP_SNDINFO;
            scm->cmsg_len = CMSG_LEN(sizeof(*snd));
            snd = (struct sctp_sndinfo *)CMSG_DATA(scm);
            memset(snd, 0, sizeof(*snd));
            snd->snd_sid = 4;
            snd->snd_ppid = htonl(FEATURE_MAGIC);
            if (sendmsg(fd, &smsg, 0) != length) {
                perror("kernel echo on newly added stream");
                return -1;
            }
        }
        puts("PASS kernel stream reconfiguration: added stream 4 carried validated data");
        return 0;
    }
}


static int
set_feature_receive_timeout(int fd)
{
    struct timeval timeout;
    timeout.tv_sec = 60;
    timeout.tv_usec = 0;
    return (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
}

static int
feature_receive_pr_sctp(int fd)
{
    uint8_t data[FEATURE_SIZE];
    char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
    struct iovec iov;
    struct msghdr msg;
    struct cmsghdr *cm;
    struct sctp_rcvinfo *ri = NULL;
    uint32_t magic;
    uint16_t value;
    ssize_t length;

    memset(&msg, 0, sizeof(msg));
    memset(control, 0, sizeof(control));
    iov.iov_base = data;
    iov.iov_len = sizeof(data);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);
    length = recvmsg(fd, &msg, 0);
    if (length != FEATURE_SIZE || !(msg.msg_flags & MSG_EOR)) {
        fprintf(stderr, "PR-SCTP reliable successor was not a complete SCTP message\n");
        return (-1);
    }
    for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
        if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
            cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
            ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
            break;
        }
    }
    if (ri == NULL) {
        fprintf(stderr, "PR-SCTP reliable successor missing SCTP_RCVINFO\n");
        return (-1);
    }
    memcpy(&magic, data, 4);
    memcpy(&value, data + 6, 2);
    if (ri->rcv_sid != FEATURE_PR_STREAM ||
        ri->rcv_ppid != htonl(FEATURE_PR_FOLLOWUP_PPID) ||
        ri->rcv_context != SERVER_CONTEXT ||
        (ri->rcv_flags & SCTP_UNORDERED) != 0 ||
        ntohl(magic) != FEATURE_MAGIC || data[4] != 1 || data[5] != 5 ||
        ntohs(value) != FEATURE_PR_STREAM ||
        memcmp(data + 12, "SCTPTEST", 8) != 0) {
        fprintf(stderr, "PR-SCTP reliable successor metadata or payload mismatch (sid=%u ppid=0x%08x context=0x%08x)\n",
                ri->rcv_sid, ri->rcv_ppid, ri->rcv_context);
        return (-1);
    }
    memcpy(&value, data + 8, 2);
    if (ntohs(value) != FEATURE_PR_FOLLOWUP_SEQUENCE) {
        fprintf(stderr, "PR-SCTP reliable successor sequence mismatch\n");
        return (-1);
    }
    memcpy(&value, data + 10, 2);
    if (ntohs(value) != 0) {
        fprintf(stderr, "PR-SCTP reliable successor unexpectedly unordered\n");
        return (-1);
    }
    data[5] = 6;
    {
        char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
        struct iovec siov;
        struct msghdr smsg;
        struct cmsghdr *scm;
        struct sctp_sndinfo *snd;

        memset(&smsg, 0, sizeof(smsg));
        memset(send_control, 0, sizeof(send_control));
        siov.iov_base = data;
        siov.iov_len = sizeof(data);
        smsg.msg_iov = &siov;
        smsg.msg_iovlen = 1;
        smsg.msg_control = send_control;
        smsg.msg_controllen = sizeof(send_control);
        scm = CMSG_FIRSTHDR(&smsg);
        scm->cmsg_level = IPPROTO_SCTP;
        scm->cmsg_type = SCTP_SNDINFO;
        scm->cmsg_len = CMSG_LEN(sizeof(struct sctp_sndinfo));
        snd = (struct sctp_sndinfo *)CMSG_DATA(scm);
        memset(snd, 0, sizeof(*snd));
        snd->snd_sid = FEATURE_PR_STREAM;
        snd->snd_ppid = htonl(FEATURE_PR_FOLLOWUP_PPID);
        if (sendmsg(fd, &smsg, 0) != FEATURE_SIZE) {
            perror("feature sendmsg PR-SCTP successor response");
            return (-1);
        }
    }
    puts("PASS kernel PR-SCTP: reliable successor received; abandoned message was not delivered");
    return (0);
}


static int
feature_wait_for_stream_reset_event(int fd, uint16_t expected_flags,
                                    uint16_t stream)
{
    uint8_t data[512];
    size_t list_offset = offsetof(struct sctp_stream_reset_event,
                                  strreset_stream_list);

    for (;;) {
        struct sctp_stream_reset_event *reset;
        ssize_t length;
        size_t count, i;
        int found = 0;

        length = recv(fd, data, sizeof(data), 0);
        if (length < 0) {
            perror("kernel recv stream-reset notification");
            return -1;
        }
        if ((size_t)length < list_offset) {
            fprintf(stderr, "truncated kernel stream-reset notification\n");
            return -1;
        }
        reset = (struct sctp_stream_reset_event *)data;
        if (reset->strreset_type != SCTP_STREAM_RESET_EVENT ||
            (reset->strreset_flags & (SCTP_STREAM_RESET_DENIED |
                                      SCTP_STREAM_RESET_FAILED)) != 0 ||
            (reset->strreset_flags & expected_flags) == 0) {
            fprintf(stderr, "unexpected kernel stream-reset notification (type=%u flags=0x%x)\n",
                    reset->strreset_type, reset->strreset_flags);
            return -1;
        }
        count = ((size_t)length - list_offset) / sizeof(uint16_t);
        for (i = 0; i < count; i++) {
            if (reset->strreset_stream_list[i] == stream) found = 1;
        }
        if (!found) {
            fprintf(stderr, "kernel stream-reset notification omitted stream %u\n",
                    (unsigned int)stream);
            return -1;
        }
        fprintf(stderr, "verified kernel stream-reset notification flags=0x%x stream=%u\n",
                reset->strreset_flags, (unsigned int)stream);
        return 0;
    }
}

#define FEATURE_AUTH_RECONFIG_CHUNK 130
#define FEATURE_AUTH_KEY_NUMBER 1
static const uint8_t feature_auth_shared_key[] = "kernel-sctp-auth-test-key-v1";

static int
feature_configure_auth(int fd)
{
    struct sctp_assoc_value auth_supported;
    struct sctp_authkey *key;
    struct sctp_authkeyid active_key;
    struct sctp_authchunk chunk;
    size_t key_length = sizeof(feature_auth_shared_key) - 1U;
    size_t option_length = sizeof(*key) + key_length;

    memset(&auth_supported, 0, sizeof(auth_supported));
    auth_supported.assoc_id = SCTP_FUTURE_ASSOC;
    auth_supported.assoc_value = 1;
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_SUPPORTED,
                   &auth_supported, sizeof(auth_supported)) < 0) {
        perror("kernel SCTP_AUTH_SUPPORTED");
        return -1;
    }

    key = (struct sctp_authkey *)calloc(1, option_length);
    if (key == NULL) return -1;
    key->sca_assoc_id = SCTP_FUTURE_ASSOC;
    key->sca_keynumber = FEATURE_AUTH_KEY_NUMBER;
    key->sca_keylength = (uint16_t)key_length;
    memcpy(key->sca_key, feature_auth_shared_key, key_length);
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_KEY,
                   key, (socklen_t)option_length) < 0) {
        perror("kernel SCTP_AUTH_KEY");
        free(key);
        return -1;
    }
    free(key);

    memset(&active_key, 0, sizeof(active_key));
    active_key.scact_assoc_id = SCTP_FUTURE_ASSOC;
    active_key.scact_keynumber = FEATURE_AUTH_KEY_NUMBER;
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_ACTIVE_KEY,
                   &active_key, sizeof(active_key)) < 0) {
        perror("kernel SCTP_AUTH_ACTIVE_KEY");
        return -1;
    }
    chunk.sauth_chunk = FEATURE_AUTH_RECONFIG_CHUNK;
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
                   &chunk, sizeof(chunk)) < 0) {
        perror("kernel SCTP_AUTH_CHUNK RE-CONFIG");
        return -1;
    }
    chunk.sauth_chunk = 193; /* ASCONF */
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
                   &chunk, sizeof(chunk)) < 0) {
        perror("kernel SCTP_AUTH_CHUNK ASCONF");
        return -1;
    }
    chunk.sauth_chunk = 128; /* ASCONF-ACK */
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
                   &chunk, sizeof(chunk)) < 0) {
        perror("kernel SCTP_AUTH_CHUNK ASCONF-ACK");
        return -1;
    }
    return 0;
}

static int
feature_verify_auth(int fd)
{
    uint8_t storage[sizeof(struct sctp_authchunks) + 64];
    struct sctp_authchunks *chunks = (struct sctp_authchunks *)storage;
    socklen_t length;
    unsigned int i;
    struct sctp_assoc_value supported;

    memset(&supported, 0, sizeof(supported));
    supported.assoc_id = SCTP_CURRENT_ASSOC;
    length = sizeof(supported);
    if (getsockopt(fd, IPPROTO_SCTP, SCTP_AUTH_SUPPORTED,
                   &supported, &length) < 0 || supported.assoc_value == 0) {
        fprintf(stderr, "kernel did not negotiate SCTP-AUTH support\\n");
        return -1;
    }
    memset(storage, 0, sizeof(storage));
    chunks->gauth_assoc_id = SCTP_CURRENT_ASSOC;
    length = sizeof(storage);
    if (getsockopt(fd, IPPROTO_SCTP, SCTP_PEER_AUTH_CHUNKS,
                   chunks, &length) < 0) {
        perror("kernel SCTP_PEER_AUTH_CHUNKS");
        return -1;
    }
    if (chunks->gauth_number_of_chunks > 64) return -1;
    for (i = 0; i < chunks->gauth_number_of_chunks; i++) {
        if (chunks->gauth_chunks[i] == FEATURE_AUTH_RECONFIG_CHUNK) {
            puts("PASS kernel SCTP-AUTH: peer requires authenticated RE-CONFIG chunks");
            return 0;
        }
    }
    fprintf(stderr, "kernel peer AUTH chunk list does not include RE-CONFIG\\n");
    return -1;
}

static int
feature_wait_for_outstanding_data(int fd)
{
    unsigned int attempt;

    for (attempt = 0; attempt < 10; attempt++) {
        struct sctp_status status;
        socklen_t length = sizeof(status);

        memset(&status, 0, sizeof(status));
        if (getsockopt(fd, IPPROTO_SCTP, SCTP_STATUS, &status, &length) < 0) {
            perror("kernel SCTP_STATUS while waiting for reset quiescence");
            return -1;
        }
        if (status.sstat_state != SCTP_ESTABLISHED) {
            fprintf(stderr, "kernel association left ESTABLISHED before stream reset (state=%u)\\n",
                    (unsigned int)status.sstat_state);
            return -1;
        }
        if (status.sstat_unackdata == 0) {
            return 0;
        }
        sleep(1);
    }
    fprintf(stderr, "kernel outgoing DATA did not drain before stream reset\\n");
    return -1;
}

static int
feature_kernel_stream_reset(int fd)
{
    uint8_t reset_storage[offsetof(struct sctp_reset_streams, srs_stream_list) +
                          sizeof(uint16_t)];
    struct sctp_reset_streams *reset =
        (struct sctp_reset_streams *)reset_storage;
    uint8_t data[FEATURE_SIZE];
    char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
    struct iovec iov;
    struct msghdr msg;
    struct cmsghdr *cm;
    struct sctp_sndinfo *snd;
    uint32_t magic = htonl(FEATURE_MAGIC);
    uint16_t stream = htons(FEATURE_RESET_SERVER_STREAM);
    uint16_t sequence = htons(700);
    uint16_t flags = 0;

    if (feature_wait_for_outstanding_data(fd) < 0) return -1;
    memset(reset_storage, 0, sizeof(reset_storage));
    reset->srs_assoc_id = SCTP_CURRENT_ASSOC;
    reset->srs_flags = SCTP_STREAM_RESET_OUTGOING;
    reset->srs_number_streams = 1;
    reset->srs_stream_list[0] = FEATURE_RESET_SERVER_STREAM;
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_RESET_STREAMS,
                   reset, sizeof(reset_storage)) < 0) {
        perror("kernel SCTP_RESET_STREAMS outgoing");
        return -1;
    }
    if (feature_wait_for_stream_reset_event(fd, SCTP_STREAM_RESET_OUTGOING_SSN,
                                            FEATURE_RESET_SERVER_STREAM) < 0) {
        return -1;
    }
    memset(data, 0, sizeof(data));
    memcpy(data, &magic, 4);
    data[4] = 1;
    data[5] = 2;
    memcpy(data + 6, &stream, 2);
    memcpy(data + 8, &sequence, 2);
    memcpy(data + 10, &flags, 2);
    memcpy(data + 12, "SCTPTEST", 8);
    memset(&msg, 0, sizeof(msg));
    memset(send_control, 0, sizeof(send_control));
    iov.iov_base = data;
    iov.iov_len = sizeof(data);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = send_control;
    msg.msg_controllen = sizeof(send_control);
    cm = CMSG_FIRSTHDR(&msg);
    cm->cmsg_level = IPPROTO_SCTP;
    cm->cmsg_type = SCTP_SNDINFO;
    cm->cmsg_len = CMSG_LEN(sizeof(struct sctp_sndinfo));
    snd = (struct sctp_sndinfo *)CMSG_DATA(cm);
    memset(snd, 0, sizeof(*snd));
    snd->snd_sid = FEATURE_RESET_SERVER_STREAM;
    snd->snd_ppid = htonl(FEATURE_MAGIC);
    if (sendmsg(fd, &msg, 0) != FEATURE_SIZE) {
        perror("kernel sendmsg post-reset probe");
        return -1;
    }
    puts("PASS kernel stream reset: outgoing SSN reset and stream reused");
    return 0;
}

static int
feature_client_stream_reset(int fd, int control_fd, int family, uint16_t remote_udp)
{
    uint8_t probe[FEATURE_SIZE], data[FEATURE_SIZE], ready[FEATURE_SIZE];
    char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
    char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
    struct iovec iov;
    struct msghdr msg;
    struct cmsghdr *cm;
    struct sctp_rcvinfo *ri = NULL;
    uint32_t magic = htonl(FEATURE_MAGIC);
    uint16_t stream = htons(FEATURE_RESET_CLIENT_STREAM);
    uint16_t sequence = htons(702);
    uint16_t flags = 0;
    ssize_t length;
    struct sockaddr_storage destination;
    socklen_t destination_length;

    memset(probe, 0, sizeof(probe));
    memcpy(probe, &magic, 4);
    probe[4] = 1;
    probe[5] = 2;
    memcpy(probe + 6, &stream, 2);
    memcpy(probe + 8, &sequence, 2);
    memcpy(probe + 10, &flags, 2);
    memcpy(probe + 12, "SCTPTEST", 8);
    memset(&msg, 0, sizeof(msg));
    memset(send_control, 0, sizeof(send_control));
    iov.iov_base = probe;
    iov.iov_len = sizeof(probe);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = send_control;
    msg.msg_controllen = sizeof(send_control);
    cm = CMSG_FIRSTHDR(&msg);
    cm->cmsg_level = IPPROTO_SCTP;
    cm->cmsg_type = SCTP_SNDINFO;
    cm->cmsg_len = CMSG_LEN(sizeof(struct sctp_sndinfo));
    {
        struct sctp_sndinfo *snd = (struct sctp_sndinfo *)CMSG_DATA(cm);
        memset(snd, 0, sizeof(*snd));
        snd->snd_sid = FEATURE_RESET_CLIENT_STREAM;
        snd->snd_ppid = htonl(FEATURE_MAGIC);
    }
    if (sendmsg(fd, &msg, 0) != FEATURE_SIZE) {
        perror("kernel sendmsg pre-reset probe");
        return -1;
    }
    if (feature_wait_for_stream_reset_event(fd, SCTP_STREAM_RESET_INCOMING_SSN,
                                            FEATURE_RESET_CLIENT_STREAM) < 0) {
        return -1;
    }

    memset(ready, 0, sizeof(ready));
    memcpy(ready, &magic, 4);
    ready[4] = 1;
    ready[5] = 8;
    memcpy(ready + 6, &stream, 2);
    {
        uint16_t ready_sequence = htons(703);
        memcpy(ready + 8, &ready_sequence, 2);
    }
    memcpy(ready + 12, "SCTPTEST", 8);
    memset(&destination, 0, sizeof(destination));
    if (family == AF_INET) {
        struct sockaddr_in *address = (struct sockaddr_in *)&destination;
#if defined(__FreeBSD__)
        address->sin_len = sizeof(*address);
#endif
        address->sin_family = AF_INET;
        address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address->sin_port = htons((uint16_t)(remote_udp + 1000U));
        destination_length = sizeof(*address);
    } else {
        struct sockaddr_in6 *address = (struct sockaddr_in6 *)&destination;
#if defined(__FreeBSD__)
        address->sin6_len = sizeof(*address);
#endif
        address->sin6_family = AF_INET6;
        address->sin6_addr = in6addr_loopback;
        address->sin6_port = htons((uint16_t)(remote_udp + 1000U));
        destination_length = sizeof(*address);
    }
    if (sendto(control_fd, ready, sizeof(ready), 0,
               (struct sockaddr *)&destination, destination_length) != FEATURE_SIZE) {
        perror("kernel sendto client-reset readiness");
        return -1;
    }

    memset(&msg, 0, sizeof(msg));
    memset(control, 0, sizeof(control));
    iov.iov_base = data;
    iov.iov_len = sizeof(data);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);
    length = recvmsg(fd, &msg, 0);
    if (length != FEATURE_SIZE || !(msg.msg_flags & MSG_EOR) ||
        (msg.msg_flags & MSG_NOTIFICATION)) {
        if (length < 0) perror("kernel recvmsg after client stream reset");
        fprintf(stderr, "kernel client-reset receive incomplete: length=%ld flags=0x%x\\n",
                (long)length, msg.msg_flags);
        return -1;
    }
    for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
        if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
            cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
            ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
            break;
        }
    }
    {
        uint32_t received_magic;
        uint16_t received_stream, received_sequence;
        memcpy(&received_magic, data, 4);
        memcpy(&received_stream, data + 6, 2);
        memcpy(&received_sequence, data + 8, 2);
        if (ri == NULL || ri->rcv_sid != FEATURE_RESET_CLIENT_STREAM ||
            ri->rcv_ssn != 0 || ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
            ri->rcv_context != SERVER_CONTEXT || ntohl(received_magic) != FEATURE_MAGIC ||
            data[4] != 1 || data[5] != 1 ||
            ntohs(received_stream) != FEATURE_RESET_CLIENT_STREAM ||
            ntohs(received_sequence) != 701 || memcmp(data + 12, "SCTPTEST", 8) != 0) {
            fprintf(stderr, "kernel validation of client-reset DATA/SSN failed\\n");
            return -1;
        }
    }
    data[5] = 2;
    memset(&msg, 0, sizeof(msg));
    memset(send_control, 0, sizeof(send_control));
    iov.iov_base = data;
    iov.iov_len = sizeof(data);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = send_control;
    msg.msg_controllen = sizeof(send_control);
    cm = CMSG_FIRSTHDR(&msg);
    cm->cmsg_level = IPPROTO_SCTP;
    cm->cmsg_type = SCTP_SNDINFO;
    cm->cmsg_len = CMSG_LEN(sizeof(struct sctp_sndinfo));
    {
        struct sctp_sndinfo *snd = (struct sctp_sndinfo *)CMSG_DATA(cm);
        memset(snd, 0, sizeof(*snd));
        snd->snd_sid = FEATURE_RESET_CLIENT_STREAM;
        snd->snd_ppid = htonl(FEATURE_MAGIC);
    }
    if (sendmsg(fd, &msg, 0) != FEATURE_SIZE) {
        perror("kernel sendmsg client-reset echo");
        return -1;
    }
    puts("PASS kernel accepted client-originated stream reset and stream reuse");
    return 0;
}



static int
serve_one_to_many_exchange(int fd, unsigned int expected_stream,
                           sctp_assoc_t *association_id_out)
{
    int association_up = 0;
    int request_seen = 0;
    sctp_assoc_t association_id = 0;

    while (!request_seen) {
        uint8_t data[128] = {0};
        char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL;
        ssize_t length;

        memset(&msg, 0, sizeof(msg));
        memset(control, 0, sizeof(control));
        iov.iov_base = data;
        iov.iov_len = sizeof(data);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        length = recvmsg(fd, &msg, 0);
        if (length < 0) {
            if (errno == EINTR) continue;
            perror("one-to-many kernel recvmsg request");
            return -1;
        }
        if (msg.msg_flags & MSG_NOTIFICATION) {
            union sctp_notification *notification =
                (union sctp_notification *)data;
            if ((size_t)length < 4U ||
                notification->sn_header.sn_type != SCTP_ASSOC_CHANGE ||
                (size_t)length < sizeof(struct sctp_assoc_change) ||
                notification->sn_assoc_change.sac_state != SCTP_COMM_UP ||
                notification->sn_assoc_change.sac_assoc_id == 0) {
                fprintf(stderr, "invalid one-to-many kernel COMM_UP notification\n");
                return -1;
            }
            association_up = 1;
            association_id = notification->sn_assoc_change.sac_assoc_id;
            fprintf(stderr, "kernel one-to-many COMM_UP stream=%u association=%u\n",
                    expected_stream, (unsigned int)association_id);
            continue;
        }
        for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP &&
                cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
                ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
                break;
            }
        }
        if (!association_up || length != FEATURE_SIZE ||
            !(msg.msg_flags & MSG_EOR) || ri == NULL ||
            ri->rcv_assoc_id != association_id ||
            ri->rcv_sid != expected_stream ||
            ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
            ri->rcv_context != SERVER_CONTEXT) {
            fprintf(stderr, "invalid one-to-many kernel request metadata\n");
            return -1;
        }
        {
            uint32_t magic;
            uint16_t stream, sequence;
            memcpy(&magic, data, 4);
            memcpy(&stream, data + 6, 2);
            memcpy(&sequence, data + 8, 2);
            if (ntohl(magic) != FEATURE_MAGIC || data[4] != 1 ||
                data[5] != 1 || ntohs(stream) != expected_stream ||
                ntohs(sequence) != (uint16_t)(800U + expected_stream) ||
                memcmp(data + 12, "SCTPTEST", 8) != 0) {
                fprintf(stderr, "one-to-many kernel request payload mismatch\n");
                return -1;
            }
        }
        data[5] = 2;
        {
            char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
            struct iovec siov;
            struct msghdr smsg;
            struct cmsghdr *scm;
            struct sctp_sndinfo *snd;
            memset(&smsg, 0, sizeof(smsg));
            memset(send_control, 0, sizeof(send_control));
            siov.iov_base = data;
            siov.iov_len = (size_t)length;
            smsg.msg_iov = &siov;
            smsg.msg_iovlen = 1;
            smsg.msg_control = send_control;
            smsg.msg_controllen = sizeof(send_control);
            scm = CMSG_FIRSTHDR(&smsg);
            scm->cmsg_level = IPPROTO_SCTP;
            scm->cmsg_type = SCTP_SNDINFO;
            scm->cmsg_len = CMSG_LEN(sizeof(struct sctp_sndinfo));
            snd = (struct sctp_sndinfo *)CMSG_DATA(scm);
            memset(snd, 0, sizeof(*snd));
            snd->snd_assoc_id = association_id;
            snd->snd_sid = ri->rcv_sid;
            snd->snd_ppid = ri->rcv_ppid;
            if (sendmsg(fd, &smsg, 0) != length) {
                perror("one-to-many kernel sendmsg");
                return -1;
            }
        }
        fprintf(stderr, "kernel routed one-to-many reply stream=%u association=%u\n",
                expected_stream, (unsigned int)association_id);
        request_seen = 1;
    }

    *association_id_out = association_id;
    return 0;
}

static int
serve_one_to_many_ack(int fd, unsigned int expected_stream,
                      sctp_assoc_t association_id)
{
    int acknowledgement_seen = 0;

    while (!acknowledgement_seen) {
        uint8_t data[128];
        char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL;
        ssize_t length;

        memset(&msg, 0, sizeof(msg));
        memset(control, 0, sizeof(control));
        iov.iov_base = data;
        iov.iov_len = sizeof(data);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        length = recvmsg(fd, &msg, 0);
        if (length < 0) {
            if (errno == EINTR) continue;
            perror("one-to-many kernel recvmsg acknowledgement");
            return -1;
        }
        if (msg.msg_flags & MSG_NOTIFICATION) continue;
        for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP &&
                cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
                ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
                break;
            }
        }
        if (length != FEATURE_SIZE || !(msg.msg_flags & MSG_EOR) ||
            ri == NULL || ri->rcv_assoc_id != association_id ||
            ri->rcv_sid != expected_stream ||
            ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
            ri->rcv_context != SERVER_CONTEXT) {
            fprintf(stderr, "invalid one-to-many association acknowledgement metadata\n");
            return -1;
        }
        {
            uint32_t magic;
            uint16_t stream, sequence;
            memcpy(&magic, data, 4);
            memcpy(&stream, data + 6, 2);
            memcpy(&sequence, data + 8, 2);
            if (ntohl(magic) != FEATURE_MAGIC || data[4] != 1 ||
                data[5] != 3 || ntohs(stream) != expected_stream ||
                ntohs(sequence) != (uint16_t)(900U + expected_stream) ||
                memcmp(data + 12, "SCTPTEST", 8) != 0) {
                fprintf(stderr, "one-to-many association acknowledgement payload mismatch\n");
                return -1;
            }
        }
        acknowledgement_seen = 1;
        fprintf(stderr, "kernel received one-to-many acknowledgement stream=%u association=%u\n",
                expected_stream, (unsigned int)association_id);
    }
    return 0;
}

static int
serve_one_to_many(uint16_t port, uint16_t remote_udp)
{
    int fd[2] = {-1, -1};
    int reuse = 1;
    unsigned int i;
    int result = 1;

    if (port == UINT16_MAX) {
        fprintf(stderr, "one-to-many SCTP port range overflows\n");
        goto out;
    }
    for (i = 0; i < 2; i++) {
        struct sockaddr_in local;
        struct sctp_initmsg init;
        struct sctp_assoc_value context;
        struct sctp_event event;
        int receive_info = 1;

        fd[i] = socket(AF_INET, SOCK_SEQPACKET, IPPROTO_SCTP);
        if (fd[i] < 0) {
            perror("one-to-many kernel socket");
            goto out;
        }
        memset(&init, 0, sizeof(init));
        init.sinit_num_ostreams = 4;
        init.sinit_max_instreams = 16;
        if (setsockopt(fd[i], SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
            set_feature_receive_timeout(fd[i]) < 0 ||
            setsockopt(fd[i], IPPROTO_SCTP, SCTP_INITMSG,
                       &init, sizeof(init)) < 0 ||
            setsockopt(fd[i], IPPROTO_SCTP, SCTP_RECVRCVINFO,
                       &receive_info, sizeof(receive_info)) < 0) {
            perror("one-to-many SCTP socket options");
            goto out;
        }
        context.assoc_id = SCTP_FUTURE_ASSOC;
        context.assoc_value = SERVER_CONTEXT;
        if (setsockopt(fd[i], IPPROTO_SCTP, SCTP_CONTEXT,
                       &context, sizeof(context)) < 0) {
            perror("one-to-many SCTP_CONTEXT");
            goto out;
        }
        memset(&event, 0, sizeof(event));
        event.se_assoc_id = SCTP_FUTURE_ASSOC;
        event.se_type = SCTP_ASSOC_CHANGE;
        event.se_on = 1;
        if (setsockopt(fd[i], IPPROTO_SCTP, SCTP_EVENT,
                       &event, sizeof(event)) < 0) {
            perror("one-to-many SCTP_EVENT");
            goto out;
        }
        {
            struct timeval receive_timeout = { 15, 0 };
            if (setsockopt(fd[i], SOL_SOCKET, SO_RCVTIMEO,
                           &receive_timeout, sizeof(receive_timeout)) < 0) {
                perror("one-to-many SO_RCVTIMEO");
                goto out;
            }
        }
#if defined(__FreeBSD__)
        if (set_remote_encapsulation(fd[i], AF_INET, remote_udp, 0) < 0) {
            perror("one-to-many remote UDP encapsulation");
            goto out;
        }
#endif
        memset(&local, 0, sizeof(local));
#if defined(__FreeBSD__)
        local.sin_len = sizeof(local);
#endif
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        local.sin_port = htons((uint16_t)(port + i));
        if (bind(fd[i], (struct sockaddr *)&local, sizeof(local)) < 0 ||
            listen(fd[i], 1) < 0) {
            perror("one-to-many kernel bind/listen");
            goto out;
        }
    }
    printf("READY feature=one-to-many sctp_ports=%u,%u remote_udp_port=%u\n",
           (unsigned int)port, (unsigned int)(port + 1U),
           (unsigned int)remote_udp);
    fflush(stdout);

    {
        sctp_assoc_t association_ids[2] = {0, 0};
        for (i = 0; i < 2; i++) {
            if (serve_one_to_many_exchange(fd[i], i, &association_ids[i]) < 0) {
                goto out;
            }
        }
        for (i = 0; i < 2; i++) {
            if (serve_one_to_many_ack(fd[i], i, association_ids[i]) < 0) {
                goto out;
            }
        }
        for (i = 0; i < 2; i++) {
            uint32_t expected_state = (i == 0) ? SCTP_SHUTDOWN_COMP : SCTP_COMM_LOST;
            int lifecycle_seen = 0;
            while (!lifecycle_seen) {
                uint8_t data[256];
                struct iovec iov;
                struct msghdr msg;
                ssize_t length;
                memset(&msg, 0, sizeof(msg));
                iov.iov_base = data;
                iov.iov_len = sizeof(data);
                msg.msg_iov = &iov;
                msg.msg_iovlen = 1;
                length = recvmsg(fd[i], &msg, 0);
                if (length < 0) {
                    if (errno == EINTR) continue;
                    perror("one-to-many kernel lifecycle recvmsg");
                    goto out;
                }
                if (!(msg.msg_flags & MSG_NOTIFICATION) ||
                    (size_t)length < sizeof(struct sctp_assoc_change)) {
                    fprintf(stderr, "unexpected one-to-many kernel lifecycle data/notification\n");
                    goto out;
                }
                {
                    union sctp_notification *notification =
                        (union sctp_notification *)data;
                    if (notification->sn_header.sn_type != SCTP_ASSOC_CHANGE ||
                        notification->sn_assoc_change.sac_assoc_id != association_ids[i] ||
                        notification->sn_assoc_change.sac_state != expected_state) {
                        fprintf(stderr, "unexpected one-to-many kernel lifecycle type=%u assoc=%u state=%u expected=%u\n",
                                (unsigned int)notification->sn_header.sn_type,
                                notification->sn_header.sn_type == SCTP_ASSOC_CHANGE ?
                                (unsigned int)notification->sn_assoc_change.sac_assoc_id : 0U,
                                notification->sn_header.sn_type == SCTP_ASSOC_CHANGE ?
                                (unsigned int)notification->sn_assoc_change.sac_state : 0U,
                                expected_state);
                        goto out;
                    }
                    lifecycle_seen = 1;
                }
            }
        }
    }
    puts("PASS kernel one-to-many lifecycle: graceful SHUTDOWN and peer ABORT notifications verified");
    puts("PASS kernel one-to-many: two SOCK_SEQPACKET associations received and replies routed by association ID");
    result = 0;
out:
    for (i = 0; i < 2; i++) {
        if (fd[i] >= 0) close(fd[i]);
    }
    return result;
}


static void
feature_log_local_addresses(int fd)
{
    struct sockaddr *addresses = NULL;
    struct sockaddr *cursor;
    int count, i;

    count = sctp_getladdrs(fd, 0, &addresses);
    if (count < 0) {
        perror("kernel sctp_getladdrs before reciprocal ADD-IP");
        return;
    }
    printf("kernel local SCTP addresses before reciprocal ADD-IP: count=%d\\n", count);
    cursor = addresses;
    for (i = 0; i < count; i++) {
        char text[INET6_ADDRSTRLEN];
        const void *address = NULL;
        size_t length;

        if (cursor->sa_family == AF_INET) {
            address = &((struct sockaddr_in *)cursor)->sin_addr;
            length = sizeof(struct sockaddr_in);
        } else if (cursor->sa_family == AF_INET6) {
            address = &((struct sockaddr_in6 *)cursor)->sin6_addr;
            length = sizeof(struct sockaddr_in6);
        } else {
            break;
        }
        if (inet_ntop(cursor->sa_family, address, text, sizeof(text)) != NULL) {
            printf("kernel local SCTP address[%d]=%s\\n", i, text);
        }
        cursor = (struct sockaddr *)((uint8_t *)cursor + length);
    }
    sctp_freeladdrs(addresses);
    fflush(stdout);
}


static int
feature_log_peer_address_info(int fd, const struct sockaddr_in *address)
{
    struct sctp_paddrinfo info;
    socklen_t info_length = sizeof(info);
    char address_text[INET_ADDRSTRLEN];

    memset(&info, 0, sizeof(info));
    memcpy(&info.spinfo_address, address, sizeof(*address));
    if (getsockopt(fd, IPPROTO_SCTP, SCTP_GET_PEER_ADDR_INFO,
                   &info, &info_length) < 0) {
        fprintf(stderr, "ADD-IP kernel: SCTP_GET_PEER_ADDR_INFO failed for 127.0.0.2: %s\n",
                strerror(errno));
        return (-1);
    }
    if (inet_ntop(AF_INET, &address->sin_addr,
                  address_text, sizeof(address_text)) == NULL) {
        (void)snprintf(address_text, sizeof(address_text), "(invalid)");
    }
    fprintf(stderr,
            "ADD-IP kernel: peer-address query address=%s state=%u cwnd=%u srtt=%u rto=%u mtu=%u\n",
            address_text, (unsigned int)info.spinfo_state,
            (unsigned int)info.spinfo_cwnd, (unsigned int)info.spinfo_srtt,
            (unsigned int)info.spinfo_rto, (unsigned int)info.spinfo_mtu);
    fflush(stderr);
    return (0);
}


static int
feature_set_peer_address_heartbeat(int fd, const struct sockaddr_in *address)
{
    struct sctp_paddrparams params;

    memset(&params, 0, sizeof(params));
    memcpy(&params.spp_address, address, sizeof(*address));
    params.spp_hbinterval = 1000;
    params.spp_pathmaxrxt = 2;
    params.spp_flags = SPP_HB_ENABLE | SPP_HB_DEMAND;
    return setsockopt(fd, IPPROTO_SCTP, SCTP_PEER_ADDR_PARAMS,
                      &params, sizeof(params));
}


static int
feature_set_primary_address(int fd, const struct sockaddr_in *address)
{
    struct sctp_setprim primary;
    struct sctp_status status;
    const struct sockaddr_in *selected;
    socklen_t length = sizeof(status);

    memset(&primary, 0, sizeof(primary));
    memcpy(&primary.ssp_addr, address, sizeof(*address));
    primary.ssp_assoc_id = 0;
    if (setsockopt(fd, IPPROTO_SCTP, SCTP_PRIMARY_ADDR,
                   &primary, sizeof(primary)) < 0) {
        return (-1);
    }
    memset(&status, 0, sizeof(status));
    if (getsockopt(fd, IPPROTO_SCTP, SCTP_STATUS,
                   &status, &length) < 0) {
        return (-1);
    }
    if (status.sstat_primary.spinfo_address.ss_family != AF_INET) {
        errno = EPROTO;
        return (-1);
    }
    selected = (const struct sockaddr_in *)&status.sstat_primary.spinfo_address;
    if (selected->sin_addr.s_addr != address->sin_addr.s_addr ||
        selected->sin_port != address->sin_port ||
        status.sstat_primary.spinfo_state != SCTP_ACTIVE) {
        errno = EADDRNOTAVAIL;
        return (-1);
    }
    return (0);
}


static int
feature_write_marker(const char *path)
{
    FILE *file;

    if (path == NULL || path[0] == '\0') {
        errno = EINVAL;
        return (-1);
    }
    file = fopen(path, "w");
    if (file == NULL) return (-1);
    if (fclose(file) != 0) return (-1);
    if (access(path, F_OK) != 0) {
        perror("ADD-IP readiness marker not visible after creation");
        return (-1);
    }
    fprintf(stderr, "ADD-IP marker created and visible: %s\\n", path);
    fflush(stderr);
    return (0);
}

static int
feature_wait_for_marker(const char *path, const char *description)
{
    unsigned int attempt;

    if (path == NULL || path[0] == '\0') {
        errno = EINVAL;
        return (-1);
    }
    fprintf(stderr, "ADD-IP kernel: waiting for %s marker path=%s\\n",
            description, path);
    fflush(stderr);
    for (attempt = 0; attempt < 60; attempt++) {
        if (access(path, F_OK) == 0) {
            fprintf(stderr, "ADD-IP kernel: observed %s marker path=%s after %u seconds\\n",
                    description, path, attempt);
            fflush(stderr);
            return (0);
        }
        if (errno != ENOENT) {
            fprintf(stderr, "ADD-IP kernel: access(%s) failed for %s: %s\\n",
                    path, description, strerror(errno));
            fflush(stderr);
            return (-1);
        }
        if (attempt % 5 == 0) {
            fprintf(stderr, "ADD-IP kernel: %s marker not present yet (attempt=%u)\\n",
                    description, attempt);
            fflush(stderr);
        }
        (void)sleep(1);
    }
    fprintf(stderr, "ADD-IP kernel: timed out waiting for %s marker path=%s\\n",
            description, path);
    fflush(stderr);
    errno = ETIMEDOUT;
    return (-1);
}

static int
serve_addip(uint16_t port, uint16_t remote_udp)
{
    int listener = -1, conn = -1, control_fd = -1, result = 1, reuse = 1;
    struct sockaddr_in local, added, original_peer;
    struct sockaddr_storage control_client;
    socklen_t control_client_length = sizeof(control_client);
    struct sctp_assoc_value asconf;
    struct sctp_assoc_value asconf_status;
    struct sctp_event event;
    struct timeval control_timeout = {60, 0};
    const char *ready_file = getenv("SCTP_ADDIP_FAILOVER_READY_FILE");
    const char *done_file = getenv("SCTP_ADDIP_FAILOVER_DONE_FILE");
    const char *go_file = getenv("SCTP_ADDIP_FAILOVER_GO_FILE");
    const char *release_file = getenv("SCTP_ADDIP_FAILOVER_RELEASE_FILE");
    int association_up = 0, address_added = 0, address_active = 0, initial_address_active = 0;

    puts("ADD-IP setup: creating native SCTP listener"); fflush(stdout);
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
    if (listener < 0) { perror("ADD-IP kernel socket"); goto out; }
    puts("ADD-IP setup: SCTP listener created"); fflush(stdout);
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        set_feature_receive_timeout(listener) < 0) {
        perror("ADD-IP listener options"); goto out;
    }
    puts("ADD-IP setup: configuring AUTH"); fflush(stdout);
    if (feature_configure_auth(listener) < 0) goto out;
    puts("ADD-IP setup: AUTH configured"); fflush(stdout);
    asconf.assoc_id = SCTP_FUTURE_ASSOC;
    asconf.assoc_value = 1;
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_ASCONF_SUPPORTED,
                   &asconf, sizeof(asconf)) < 0) {
        perror("kernel SCTP_ASCONF_SUPPORTED"); goto out;
    }
    puts("ADD-IP setup: ASCONF configured for future associations"); fflush(stdout);
    memset(&event, 0, sizeof(event));
    event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE;
    event.se_on = 1;
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("ADD-IP association event"); goto out;
    }
    event.se_type = SCTP_PEER_ADDR_CHANGE;
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("ADD-IP peer address event"); goto out;
    }
    event.se_type = SCTP_SHUTDOWN_EVENT;
    if (setsockopt(listener, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("ADD-IP shutdown event"); goto out;
    }
    puts("ADD-IP setup: SCTP notifications configured"); fflush(stdout);
#if defined(__FreeBSD__)
    puts("ADD-IP setup: configuring UDP encapsulation"); fflush(stdout);
    if (set_remote_encapsulation(listener, AF_INET, remote_udp, 1) < 0) {
        perror("ADD-IP UDP encapsulation"); goto out;
    }
    puts("ADD-IP setup: UDP encapsulation configured"); fflush(stdout);
#endif
    memset(&local, 0, sizeof(local));
#if defined(__FreeBSD__)
    local.sin_len = sizeof(local);
#endif
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons(port);
    puts("ADD-IP setup: binding/listening"); fflush(stdout);
    if (bind(listener, (struct sockaddr *)&local, sizeof(local)) < 0 ||
        listen(listener, 1) < 0) {
        perror("ADD-IP kernel bind/listen"); goto out;
    }
    puts("ADD-IP setup: listener ready"); fflush(stdout);
    printf("READY feature=addip sctp_port=%u remote_udp_port=%u\\n",
           (unsigned int)port, (unsigned int)remote_udp);
    fflush(stdout);
    puts("ADD-IP kernel: waiting for client association");
    fflush(stdout);
    conn = accept(listener, NULL, NULL);
    if (conn < 0) { perror("ADD-IP kernel accept"); goto out; }
    puts("ADD-IP kernel: accepted client association");
    fflush(stdout);
    if (set_feature_receive_timeout(conn) < 0 || feature_verify_auth(conn) < 0) goto out;
    memset(&asconf_status, 0, sizeof(asconf_status));
    asconf_status.assoc_id = 0;
    {
        socklen_t asconf_status_length = sizeof(asconf_status);
        if (getsockopt(conn, IPPROTO_SCTP, SCTP_ASCONF_SUPPORTED,
                       &asconf_status, &asconf_status_length) < 0) {
            perror("ADD-IP kernel SCTP_ASCONF_SUPPORTED query");
            goto out;
        }
    }
    fprintf(stderr, "ADD-IP kernel: negotiated ASCONF support=%u\\n",
            asconf_status.assoc_value);
    fflush(stderr);

    while (!association_up || !address_added || !address_active || !initial_address_active) {
        uint8_t buffer[512];
        struct iovec iov;
        struct msghdr msg;
        ssize_t length;
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = buffer;
        iov.iov_len = sizeof(buffer);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        length = recvmsg(conn, &msg, 0);
        if (length < 0) {
            int receive_error = errno;
            if (receive_error == EAGAIN || receive_error == EWOULDBLOCK) {
                struct sockaddr_in added;
                memset(&added, 0, sizeof(added));
#if defined(__FreeBSD__)
                added.sin_len = sizeof(added);
#endif
                added.sin_family = AF_INET;
                added.sin_addr.s_addr = htonl(0x7f000002U);
                added.sin_port = htons((uint16_t)(port + 1000U));
                puts("ADD-IP kernel: notification wait expired; querying peer-address state");
                fflush(stdout);
                (void)feature_log_peer_address_info(conn, &added);
            }
            if (receive_error == EINTR) continue;
            errno = receive_error;
            perror("ADD-IP waiting for notification"); goto out;
        }
        if (!(msg.msg_flags & MSG_NOTIFICATION) ||
            (size_t)length < 8U) {
            fprintf(stderr, "unexpected data before ADD-IP confirmation\\n"); goto out;
        }
        {
            union sctp_notification *notification = (union sctp_notification *)buffer;
            fprintf(stderr, "ADD-IP kernel notification type=%u length=%ld flags=0x%x\\n",
                    notification->sn_header.sn_type, (long)length, msg.msg_flags);
            fflush(stderr);
            if (notification->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
                (size_t)length >= sizeof(struct sctp_assoc_change)) {
                if (notification->sn_assoc_change.sac_state == SCTP_COMM_UP) {
                    association_up = 1;
                    puts("ADD-IP kernel: COMM_UP notification received");
                    fflush(stdout);
                } else if (notification->sn_assoc_change.sac_state == SCTP_COMM_LOST ||
                           notification->sn_assoc_change.sac_state == SCTP_CANT_STR_ASSOC) {
                    fprintf(stderr, "ADD-IP association failed state=%u error=%u\\n",
                            notification->sn_assoc_change.sac_state,
                            notification->sn_assoc_change.sac_error);
                    goto out;
                }
            } else if (notification->sn_header.sn_type == SCTP_PEER_ADDR_CHANGE &&
                       (size_t)length >= sizeof(struct sctp_paddr_change)) {
                const struct sctp_paddr_change *change = &notification->sn_paddr_change;
                char address_text[INET_ADDRSTRLEN] = "(non-IPv4)";
                if (change->spc_aaddr.ss_family == AF_INET) {
                    (void)inet_ntop(AF_INET,
                        &((const struct sockaddr_in *)&change->spc_aaddr)->sin_addr,
                        address_text, sizeof(address_text));
                }
                fprintf(stderr, "ADD-IP kernel peer-address notification state=%u family=%d address=%s\\n",
                        change->spc_state, change->spc_aaddr.ss_family, address_text);
                fflush(stderr);
                if (change->spc_aaddr.ss_family == AF_INET) {
                    const struct sockaddr_in *address =
                        (const struct sockaddr_in *)&change->spc_aaddr;
                    if (address->sin_addr.s_addr == htonl(0x7f000004U) &&
                        (change->spc_state == SCTP_ADDR_AVAILABLE ||
                         change->spc_state == SCTP_ADDR_CONFIRMED)) {
                        initial_address_active = 1;
                        puts("PASS kernel RFC 5061 initial multihoming: INIT advertised active peer address 127.0.0.4 alongside 127.0.0.1");
                        fflush(stdout);
                    } else if (address->sin_addr.s_addr == htonl(0x7f000002U)) {
                        if (change->spc_state == SCTP_ADDR_ADDED && !address_added) {
                            address_added = 1;
                            memset(&added, 0, sizeof(added));
#if defined(__FreeBSD__)
                            added.sin_len = sizeof(added);
#endif
                            added.sin_family = AF_INET;
                            added.sin_addr.s_addr = htonl(0x7f000002U);
                            if (port > UINT16_MAX - 1000U) goto out;
                            added.sin_port = htons((uint16_t)(port + 1000U));
                            puts("ADD-IP kernel: peer address 127.0.0.2 added; enabling heartbeat");
                            fflush(stdout);
                            if (feature_set_peer_address_heartbeat(conn, &added) < 0) {
                                perror("kernel enable heartbeat for peer address 127.0.0.2");
                                goto out;
                            }
                        } else if (change->spc_state == SCTP_ADDR_AVAILABLE ||
                                   change->spc_state == SCTP_ADDR_CONFIRMED) {
                            address_active = 1;
                            puts("PASS kernel RFC 5061 ADD-IP: peer address 127.0.0.2 became active");
                            fflush(stdout);
                        }
                    }
                }
            }
        }
    }
    feature_log_local_addresses(conn);
    memset(&added, 0, sizeof(added));
#if defined(__FreeBSD__)
    added.sin_len = sizeof(added);
#endif
    added.sin_family = AF_INET;
    added.sin_addr.s_addr = htonl(0x7f000002U);
    if (port > UINT16_MAX - 1000U) goto out;
    added.sin_port = htons((uint16_t)(port + 1000U));
    puts("ADD-IP kernel: peer address 127.0.0.2 is confirmed active");
    fflush(stdout);
    puts("ADD-IP kernel: selecting peer 127.0.0.2 as primary");
    fflush(stdout);
    if (feature_set_primary_address(conn, &added) < 0) {
        perror("kernel SCTP_PRIMARY_ADDR for active peer 127.0.0.2");
        goto out;
    }
    puts("PASS kernel SCTP_PRIMARY_ADDR: selected and queried active peer path 127.0.0.2");
    fflush(stdout);
    memset(&added, 0, sizeof(added));
#if defined(__FreeBSD__)
    added.sin_len = sizeof(added);
#endif
    added.sin_family = AF_INET;
    added.sin_addr.s_addr = htonl(0x7f000003U);
    added.sin_port = htons(port);
    puts("ADD-IP kernel: initiating reciprocal bindx for 127.0.0.3");
    fflush(stdout);
    if (sctp_bindx(conn, (struct sockaddr *)&added, 1, SCTP_BINDX_ADD_ADDR) < 0) {
        perror("kernel reciprocal sctp_bindx ADD-IP");
        goto out;
    }
    puts("ADD-IP kernel: reciprocal bindx completed");
    fflush(stdout);
    puts("kernel initiated reciprocal ADD-IP for 127.0.0.3");
    fflush(stdout);
    if (remote_udp > UINT16_MAX - 1000U) goto out;
    {
        struct sockaddr_in control_target;
        memset(&control_target, 0, sizeof(control_target));
#if defined(__FreeBSD__)
        control_target.sin_len = sizeof(control_target);
#endif
        control_target.sin_family = AF_INET;
        control_target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        control_target.sin_port = htons((uint16_t)(remote_udp + 1000U));
        control_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (control_fd < 0 ||
            setsockopt(control_fd, SOL_SOCKET, SO_RCVTIMEO,
                       &control_timeout, sizeof(control_timeout)) < 0 ||
            sendto(control_fd, "ADDIP-OK", 8, 0,
                   (struct sockaddr *)&control_target, sizeof(control_target)) != 8) {
            perror("ADD-IP control confirmation send/timeout"); goto out;
        }
    }
    {
        uint8_t control_message[64];
        ssize_t control_length;

        if (ready_file == NULL || done_file == NULL) {
            fprintf(stderr, "ADD-IP failover control file paths are not configured\n");
            goto out;
        }
        puts("ADD-IP kernel: waiting for client peer-path activation and FAILOVER-READY");
        fflush(stdout);
        control_length = recvfrom(control_fd, control_message, sizeof(control_message),
                                  0, (struct sockaddr *)&control_client,
                                  &control_client_length);
        puts("ADD-IP kernel: received client failover control message");
        fflush(stdout);
        if (control_length != (ssize_t)(sizeof("FAILOVER-READY") - 1) ||
            memcmp(control_message, "FAILOVER-READY", sizeof("FAILOVER-READY") - 1) != 0) {
            if (control_length < 0) perror("ADD-IP waiting for failover readiness");
            else fprintf(stderr, "invalid ADD-IP failover readiness message\n");
            goto out;
        }
        /*
         * The client sends FAILOVER-READY only after it has processed the
         * reciprocal ADD-IP notification and restored its original primary.
         * Restore the kernel peer path here, using the SCTP port (not the
         * UDP control port), before the harness installs the impairment.
         */
        memset(&original_peer, 0, sizeof(original_peer));
#if defined(__FreeBSD__)
        original_peer.sin_len = sizeof(original_peer);
#endif
        original_peer.sin_family = AF_INET;
        original_peer.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        original_peer.sin_port = htons((uint16_t)(port + 1000U));
        if (feature_set_peer_address_heartbeat(conn, &original_peer) < 0) {
            perror("kernel configure primary peer path failure detection");
            goto out;
        }
        puts("Configured kernel primary peer path heartbeat=1000ms pathmaxrxt=2");
        if (feature_set_primary_address(conn, &original_peer) < 0) {
            perror("kernel restore original primary peer path 127.0.0.1");
            goto out;
        }
        puts("PASS kernel SCTP_PRIMARY_ADDR: restored original primary peer path 127.0.0.1 before impairment");
        fflush(stdout);
        fprintf(stdout, "ADD-IP kernel: signalling readiness marker path=%s\\n",
                ready_file != NULL ? ready_file : "(unset)");
        fflush(stdout);
        if (feature_write_marker(ready_file) < 0) {
            perror("ADD-IP writing impairment-ready marker");
            goto out;
        }
        puts("ADD-IP kernel: waiting for harness to install primary-path impairment");
        fflush(stdout);
        if (feature_wait_for_marker(go_file, "GO") < 0) {
            perror("ADD-IP waiting for impairment GO signal");
            goto out;
        }
        puts("ADD-IP kernel: impairment GO marker received");
        fflush(stdout);
        puts("ADD-IP kernel: impairment installed; notifying client");
        fflush(stdout);
        const struct sockaddr_in *control_peer =
            (const struct sockaddr_in *)&control_client;
        fprintf(stdout, "ADD-IP kernel: sending FAILOVER-GO to %s:%u\n",
                inet_ntoa(control_peer->sin_addr), ntohs(control_peer->sin_port));
        fflush(stdout);
        if (sendto(control_fd, "FAILOVER-GO", sizeof("FAILOVER-GO") - 1, 0,
                   (struct sockaddr *)&control_client, control_client_length) !=
            (ssize_t)(sizeof("FAILOVER-GO") - 1)) {
            perror("ADD-IP failover go notification");
            goto out;
        }
        puts("ADD-IP kernel: FAILOVER-GO datagram sent; waiting for tagged SCTP payload");
        fflush(stdout);
    }
    {
        static const char request[] = "usrsctp-kernel-addip-failover-check-v1";
        char received[sizeof(request)];
        ssize_t length;
        int message_flags;

        for (;;) {
            struct iovec iov;
            struct msghdr msg;

            memset(&msg, 0, sizeof(msg));
            iov.iov_base = received;
            iov.iov_len = sizeof(received);
            msg.msg_iov = &iov;
            msg.msg_iovlen = 1;
            length = recvmsg(conn, &msg, 0);
            if (length < 0) {
                if (errno == EINTR) continue;
                perror("kernel receiving ADD-IP failover payload");
                goto out;
            }
            message_flags = msg.msg_flags;
            if (message_flags & MSG_NOTIFICATION) continue;
            break;
        }
        if (length != (ssize_t)(sizeof(request) - 1) ||
            memcmp(received, request, sizeof(request) - 1) != 0) {
            fprintf(stderr, "kernel received invalid ADD-IP failover payload\n");
            goto out;
        }
        puts("PASS kernel received tagged request sent over the usrsctp alternate peer path");
        fflush(stdout);
        /*
         * Confirm the SCTP payload over the separate test-control channel.
         * The payload itself has already crossed the impaired SCTP path; the
         * control acknowledgement avoids making this one-way failover test
         * depend on reverse-path address selection.
         */
        if (sendto(control_fd, "FAILOVER-RECEIVED",
                   sizeof("FAILOVER-RECEIVED") - 1, 0,
                   (struct sockaddr *)&control_client,
                   control_client_length) !=
            (ssize_t)(sizeof("FAILOVER-RECEIVED") - 1)) {
            perror("kernel failover receive acknowledgement");
            goto out;
        }
        puts("PASS kernel received tagged SCTP payload over alternate peer path 127.0.0.3");
        fflush(stdout);
    }
    {
        uint8_t control_message[64];
        ssize_t control_length;
        control_client_length = sizeof(control_client);
        control_length = recvfrom(control_fd, control_message,
                                  sizeof(control_message), 0,
                                  (struct sockaddr *)&control_client,
                                  &control_client_length);

        if (control_length != (ssize_t)(sizeof("FAILOVER-DONE") - 1) ||
            memcmp(control_message, "FAILOVER-DONE", sizeof("FAILOVER-DONE") - 1) != 0) {
            if (control_length < 0) perror("ADD-IP waiting for failover completion");
            else fprintf(stderr, "invalid ADD-IP failover completion message\n");
            goto out;
        }
        fprintf(stderr, "ADD-IP kernel: received FAILOVER-DONE control message\n");
        fflush(stderr);
        fprintf(stderr, "ADD-IP kernel: writing server completion marker %s\n", done_file);
        fflush(stderr);
        if (feature_write_marker(done_file) < 0 ||
            feature_wait_for_marker(release_file, "cleanup-release") < 0) {
            perror("ADD-IP waiting for impairment cleanup release signal");
            goto out;
        }
        puts("ADD-IP kernel: cleanup-release marker received");
        fflush(stdout);
        if (sendto(control_fd, "FAILOVER-RELEASE", sizeof("FAILOVER-RELEASE") - 1,
                   0, (struct sockaddr *)&control_client, control_client_length) !=
            (ssize_t)(sizeof("FAILOVER-RELEASE") - 1)) {
            perror("ADD-IP failover release notification");
            goto out;
        }
    }
    {
        uint8_t control_message[64];
        ssize_t control_length;
        int peer_address_removed = 0;
        struct sockaddr_in removed;
        memset(&removed, 0, sizeof(removed));
#if defined(__FreeBSD__)
        removed.sin_len = sizeof(removed);
#endif
        removed.sin_family = AF_INET;
        removed.sin_addr.s_addr = htonl(0x7f000003U);
        removed.sin_port = htons(port);
        if (sendto(control_fd, "REMOVE-CLIENT-ADDRESS",
                   sizeof("REMOVE-CLIENT-ADDRESS") - 1, 0,
                   (struct sockaddr *)&control_client, control_client_length) !=
            (ssize_t)(sizeof("REMOVE-CLIENT-ADDRESS") - 1)) {
            perror("ADD-IP request client address removal");
            goto out;
        }
        control_length = recvfrom(control_fd, control_message,
                                  sizeof(control_message), 0, NULL, NULL);
        if (control_length != (ssize_t)(sizeof("CLIENT-ADDRESS-REMOVED") - 1) ||
            memcmp(control_message, "CLIENT-ADDRESS-REMOVED",
                   sizeof("CLIENT-ADDRESS-REMOVED") - 1) != 0) {
            if (control_length < 0) perror("ADD-IP waiting for client address removal");
            else fprintf(stderr, "invalid client address-removal acknowledgement\\n");
            goto out;
        }
        puts("ADD-IP kernel: waiting for peer 127.0.0.2 removal acknowledgement");
        fflush(stdout);
        while (!peer_address_removed) {
            uint8_t notification_buffer[512];
            struct iovec notification_iov;
            struct msghdr notification_msg;
            ssize_t notification_length;
            memset(&notification_msg, 0, sizeof(notification_msg));
            notification_iov.iov_base = notification_buffer;
            notification_iov.iov_len = sizeof(notification_buffer);
            notification_msg.msg_iov = &notification_iov;
            notification_msg.msg_iovlen = 1;
            notification_length = recvmsg(conn, &notification_msg, 0);
            if (notification_length < 0) {
                if (errno == EINTR) continue;
                perror("kernel waiting for peer address removal notification");
                goto out;
            }
            fprintf(stderr, "ADD-IP removal receive: length=%ld flags=0x%x\\n",
                    (long)notification_length, notification_msg.msg_flags);
            if (!(notification_msg.msg_flags & MSG_NOTIFICATION) ||
                (size_t)notification_length < 8U) {
                fprintf(stderr, "unexpected SCTP data while waiting for peer address removal (length=%ld flags=0x%x)\\n",
                        (long)notification_length, notification_msg.msg_flags);
                goto out;
            }
            fprintf(stderr, "ADD-IP removal notification type=%u\\n",
                    ((union sctp_notification *)notification_buffer)->sn_header.sn_type);
            if (((union sctp_notification *)notification_buffer)->sn_header.sn_type ==
                SCTP_PEER_ADDR_CHANGE &&
                (size_t)notification_length >= sizeof(struct sctp_paddr_change)) {
                const struct sctp_paddr_change *change =
                    &((union sctp_notification *)notification_buffer)->sn_paddr_change;
                if (change->spc_aaddr.ss_family == AF_INET &&
                    ((const struct sockaddr_in *)&change->spc_aaddr)->sin_addr.s_addr ==
                        htonl(0x7f000002U) &&
                    change->spc_state == SCTP_ADDR_REMOVED) {
                    peer_address_removed = 1;
                }
            }
        }
        puts("PASS kernel RFC 5061 address removal: peer 127.0.0.2 removal notification received");
        fflush(stdout);
        if (sendto(control_fd, "CLIENT-ADDRESS-REMOVED-ACK",
                   sizeof("CLIENT-ADDRESS-REMOVED-ACK") - 1, 0,
                   (struct sockaddr *)&control_client, control_client_length) !=
            (ssize_t)(sizeof("CLIENT-ADDRESS-REMOVED-ACK") - 1)) {
            perror("ADD-IP acknowledge client local-address removal");
            goto out;
        }
        if (sctp_bindx(conn, (struct sockaddr *)&removed, 1,
                       SCTP_BINDX_REM_ADDR) < 0) {
            perror("kernel sctp_bindx REMOVE_ADDR 127.0.0.3");
            goto out;
        }
        puts("ADD-IP kernel: removed local address 127.0.0.3; waiting for client peer-removal notification");
        fflush(stdout);
        control_length = recvfrom(control_fd, control_message,
                                  sizeof(control_message), 0, NULL, NULL);
        if (control_length != (ssize_t)(sizeof("PEER-ADDRESS-REMOVED") - 1) ||
            memcmp(control_message, "PEER-ADDRESS-REMOVED",
                   sizeof("PEER-ADDRESS-REMOVED") - 1) != 0) {
            if (control_length < 0) perror("ADD-IP waiting for address-removal completion");
            else fprintf(stderr, "invalid peer address-removal completion\\n");
            goto out;
        }
    }
    for (;;) {
        uint8_t buffer[256];
        struct iovec iov;
        struct msghdr msg;
        ssize_t length;
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = buffer;
        iov.iov_len = sizeof(buffer);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        length = recvmsg(conn, &msg, 0);
        if (length < 0) {
            if (errno == EINTR) continue;
            perror("ADD-IP waiting for client shutdown"); goto out;
        }
        if (length == 0) break;
        if ((msg.msg_flags & MSG_NOTIFICATION) &&
            (size_t)length >= 8U &&
            ((union sctp_notification *)buffer)->sn_header.sn_type == SCTP_SHUTDOWN_EVENT) {
            break;
        }
    }
    result = 0;
out:
    if (control_fd >= 0) close(control_fd);
    if (conn >= 0) close(conn);
    if (listener >= 0) close(listener);
    return result;
}

static int
serve_feature(int family, uint16_t port, uint16_t remote_udp, int enable_idata, int test_idata_data, int interleaving_policy, int test_reconfig, int test_stream_add, int test_kernel_reset, int test_client_reset, int test_auth, int test_pr_sctp)
{
    int listener = -1, conn = -1, control_fd = -1, result = 1, reuse = 1;
    unsigned int i;
    unsigned int next_ordered[4] = {0, 0, 0, 0};
    uint16_t seen_sequences = 0;
    struct sctp_assoc_value receive_context;

    (void)remote_udp;

    listener = socket(family, SOCK_STREAM, IPPROTO_SCTP);
    if (listener < 0) { perror("feature socket"); goto out; }
    if (test_idata_data || test_reconfig) {
        if (port > UINT16_MAX - 1000U) {
            fprintf(stderr, "I-DATA test-control port overflow\n");
            goto out;
        }
        control_fd = socket(family, SOCK_DGRAM, IPPROTO_UDP);
        if (control_fd < 0) {
            perror("I-DATA test-control UDP socket");
            goto out;
        }
        if (set_feature_receive_timeout(control_fd) < 0) {
            perror("I-DATA test-control UDP timeout");
            goto out;
        }
        if (family == AF_INET) {
            struct sockaddr_in control_address;
            memset(&control_address, 0, sizeof(control_address));
#if defined(__FreeBSD__)
            control_address.sin_len = sizeof(control_address);
#endif
            control_address.sin_family = AF_INET;
            control_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            control_address.sin_port = htons((uint16_t)(port + 1000U));
            if (bind(control_fd, (struct sockaddr *)&control_address,
                     sizeof(control_address)) < 0) {
                perror("I-DATA test-control IPv4 bind");
                goto out;
            }
        } else {
            struct sockaddr_in6 control_address;
            memset(&control_address, 0, sizeof(control_address));
#if defined(__FreeBSD__)
            control_address.sin6_len = sizeof(control_address);
#endif
            control_address.sin6_family = AF_INET6;
            control_address.sin6_addr = in6addr_loopback;
            control_address.sin6_port = htons((uint16_t)(port + 1000U));
            if (bind(control_fd, (struct sockaddr *)&control_address,
                     sizeof(control_address)) < 0) {
                perror("I-DATA test-control IPv6 bind");
                goto out;
            }
        }
    }

    {
        struct sctp_initmsg init;
        memset(&init, 0, sizeof(init));
        init.sinit_num_ostreams = 4;
        init.sinit_max_instreams = 16;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_INITMSG,
                       &init, sizeof(init)) < 0) {
            perror("feature SCTP_INITMSG");
            goto out;
        }
    }
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        set_feature_receive_timeout(listener) < 0) {
        perror("feature listener options"); goto out;
    }
    if (enable_idata) {
        struct sctp_assoc_value option;
        int interleave = 2;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_FRAGMENT_INTERLEAVE, &interleave, sizeof(interleave)) < 0) { perror("SCTP_FRAGMENT_INTERLEAVE listener"); goto out; }
        option.assoc_id = SCTP_FUTURE_ASSOC; option.assoc_value = 1;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_INTERLEAVING_SUPPORTED, &option, sizeof(option)) < 0) { perror("SCTP_INTERLEAVING_SUPPORTED"); goto out; }
    }
    {
        int receive_info = 1;
        receive_context.assoc_id = SCTP_FUTURE_ASSOC;
        receive_context.assoc_value = SERVER_CONTEXT;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_RECVRCVINFO,
                       &receive_info, sizeof(receive_info)) < 0) {
            perror("listener SCTP_RECVRCVINFO");
            goto out;
        }
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_CONTEXT,
                       &receive_context, sizeof(receive_context)) < 0) {
            perror("listener SCTP_CONTEXT");
            goto out;
        }
    }
    if (test_auth && feature_configure_auth(listener) < 0) goto out;
    if (test_reconfig) {
        struct sctp_event event;
        struct sctp_assoc_value reset;
        memset(&event, 0, sizeof(event));
        event.se_assoc_id = SCTP_FUTURE_ASSOC; event.se_type = SCTP_STREAM_CHANGE_EVENT; event.se_on = 1;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) { perror("SCTP_EVENT stream change"); goto out; }
        event.se_type = SCTP_STREAM_RESET_EVENT;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) { perror("SCTP_EVENT stream reset"); goto out; }
        reset.assoc_id = SCTP_FUTURE_ASSOC;
        reset.assoc_value = SCTP_ENABLE_RESET_STREAM_REQ | SCTP_ENABLE_CHANGE_ASSOC_REQ;
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_ENABLE_STREAM_RESET, &reset, sizeof(reset)) < 0) { perror("SCTP_ENABLE_STREAM_RESET"); goto out; }
    }
#if defined(SCTP_STREAM_SCHEDULER)
    if (enable_idata) {
        struct sctp_assoc_value scheduler_option;
        scheduler_option.assoc_id = SCTP_FUTURE_ASSOC;
        scheduler_option.assoc_value = 2; /* Linux SCTP_SS_RR */
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_STREAM_SCHEDULER,
                       &scheduler_option, sizeof(scheduler_option)) < 0) {
            perror("SCTP_STREAM_SCHEDULER round-robin"); goto out;
        }
    }
#elif defined(SCTP_PLUGGABLE_SS)
    if (enable_idata) {
        struct sctp_assoc_value scheduler_option;
        scheduler_option.assoc_id = SCTP_FUTURE_ASSOC;
        scheduler_option.assoc_value = 2; /* SCTP_SS_ROUND_ROBIN_PACKET */
        if (setsockopt(listener, IPPROTO_SCTP, SCTP_PLUGGABLE_SS,
                       &scheduler_option, sizeof(scheduler_option)) < 0) {
            perror("SCTP_PLUGGABLE_SS round-robin-packet"); goto out;
        }
    }
#endif
#if defined(__FreeBSD__)
    if (set_remote_encapsulation(listener, family, remote_udp, 1) < 0) {
        perror("feature listener encapsulation"); goto out;
    }
#endif
    if (family == AF_INET) {
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
#if defined(__FreeBSD__)
        a.sin_len = sizeof(a);
#endif
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(port);
        if (bind(listener, (struct sockaddr *)&a, sizeof(a)) < 0) {
            perror("feature IPv4 bind"); goto out;
        }
    } else {
        struct sockaddr_in6 a;
        int only = 1;
        memset(&a, 0, sizeof(a));
#if defined(__FreeBSD__)
        a.sin6_len = sizeof(a);
#endif
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_loopback;
        a.sin6_port = htons(port);
        if (setsockopt(listener, IPPROTO_IPV6, IPV6_V6ONLY, &only, sizeof(only)) < 0 ||
            bind(listener, (struct sockaddr *)&a, sizeof(a)) < 0) {
            perror("feature IPv6 bind"); goto out;
        }
    }
    if (listen(listener, 1) < 0) { perror("feature listen"); goto out; }
    printf("READY feature=%s family=%s sctp_port=%u\n",
           test_reconfig ? "stream-reconfiguration" : "idata",
           family == AF_INET ? "IPv4" : "IPv6", (unsigned int)port);
    fflush(stdout);
    conn = accept(listener, NULL, NULL);
    if (conn < 0) { perror("feature accept"); goto out; }
    if (set_feature_receive_timeout(conn) < 0) { perror("feature accepted timeout"); goto out; }
    if (test_auth && feature_verify_auth(conn) < 0) goto out;
#if defined(SCTP_STREAM_SCHEDULER)
    if (enable_idata) {
        struct sctp_assoc_value scheduler_option;
        socklen_t scheduler_length = sizeof(scheduler_option);
        scheduler_option.assoc_id = SCTP_CURRENT_ASSOC;
        scheduler_option.assoc_value = 2; /* Linux SCTP_SS_RR */
        if (setsockopt(conn, IPPROTO_SCTP, SCTP_STREAM_SCHEDULER,
                       &scheduler_option, sizeof(scheduler_option)) < 0) {
            perror("SCTP_STREAM_SCHEDULER current association"); goto out;
        }
        if (getsockopt(conn, IPPROTO_SCTP, SCTP_STREAM_SCHEDULER,
                       &scheduler_option, &scheduler_length) < 0) {
            perror("getsockopt SCTP_STREAM_SCHEDULER"); goto out;
        }
        fprintf(stderr, "kernel stream scheduler=%u\n", scheduler_option.assoc_value);
    }
#elif defined(SCTP_PLUGGABLE_SS)
    if (enable_idata) {
        struct sctp_assoc_value scheduler_option;
        socklen_t scheduler_length = sizeof(scheduler_option);
        scheduler_option.assoc_id = SCTP_CURRENT_ASSOC;
        scheduler_option.assoc_value = 2; /* SCTP_SS_ROUND_ROBIN_PACKET */
        if (setsockopt(conn, IPPROTO_SCTP, SCTP_PLUGGABLE_SS,
                       &scheduler_option, sizeof(scheduler_option)) < 0) {
            perror("SCTP_PLUGGABLE_SS current association"); goto out;
        }
        if (getsockopt(conn, IPPROTO_SCTP, SCTP_PLUGGABLE_SS,
                       &scheduler_option, &scheduler_length) < 0) {
            perror("getsockopt SCTP_PLUGGABLE_SS"); goto out;
        }
        fprintf(stderr, "kernel stream scheduler=%u\n", scheduler_option.assoc_value);
    }
#endif
#if defined(__FreeBSD__)
    if (set_remote_encapsulation(conn, family, remote_udp, 0) < 0) {
        perror("feature accepted encapsulation"); goto out;
    }
#endif
    if (enable_idata) {
        {
            struct sctp_assoc_value status;
            socklen_t status_length = sizeof(status);
            status.assoc_id = SCTP_CURRENT_ASSOC;
            if (getsockopt(conn, IPPROTO_SCTP, SCTP_INTERLEAVING_SUPPORTED,
                           &status, &status_length) < 0) {
                perror("getsockopt SCTP_INTERLEAVING_SUPPORTED"); goto out;
            }
            fprintf(stderr, "kernel association I-DATA negotiated=%u\n",
                    status.assoc_value);
            if (status.assoc_value == 0) {
                fprintf(stderr, "kernel association did not negotiate I-DATA\n");
                goto out;
            }
        }
        {
            int partial_point = PARTIAL_DELIVERY_POINT;
            if (setsockopt(conn, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT,
                           &partial_point, sizeof(partial_point)) < 0) {
                perror("SCTP_PARTIAL_DELIVERY_POINT"); goto out;
            }
        }
        {
            int interleave = 2;
            if (setsockopt(conn, IPPROTO_SCTP, SCTP_FRAGMENT_INTERLEAVE,
                           &interleave, sizeof(interleave)) < 0) {
                perror("SCTP_FRAGMENT_INTERLEAVE"); goto out;
            }
        }
    
    }
    for (i = 0; i < FEATURE_COUNT; i++) {
        uint8_t data[128];
        char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL;
        ssize_t n;
        uint32_t magic;
        uint16_t v, sid, seq, flags;

        memset(&msg, 0, sizeof(msg));
        memset(control, 0, sizeof(control));
        iov.iov_base = data;
        iov.iov_len = sizeof(data);
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        n = recvmsg(conn, &msg, 0);
        if (n != FEATURE_SIZE || !(msg.msg_flags & MSG_EOR)) {
            fprintf(stderr, "feature received incomplete SCTP message\n");
            goto out;
        }
        for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
                ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
                break;
            }
        }
        if (ri == NULL) { fprintf(stderr, "missing SCTP_RCVINFO\n"); goto out; }
        memcpy(&magic, data, 4);
        memcpy(&v, data + 6, 2); sid = ntohs(v);
        memcpy(&v, data + 8, 2); seq = ntohs(v);
        memcpy(&v, data + 10, 2); flags = ntohs(v);
        {
            uint16_t expected_sid;
            uint16_t expected_flags;

            if (seq < FEATURE_ORDERED_COUNT) {
                expected_sid = (uint16_t)(seq % 4);
                expected_flags = 0;
            } else {
                expected_sid = (uint16_t)(seq - FEATURE_ORDERED_COUNT);
                expected_flags = 1;
            }
            if (ntohl(magic) != FEATURE_MAGIC || data[4] != 1 || data[5] != 1 ||
                seq >= FEATURE_COUNT || sid != expected_sid ||
                flags != expected_flags || ri->rcv_sid != sid ||
                ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
                ri->rcv_context != SERVER_CONTEXT ||
                (((ri->rcv_flags & SCTP_UNORDERED) != 0) != (flags != 0)) ||
                memcmp(data + 12, "SCTPTEST", 8) != 0) {
                fprintf(stderr,
                        "kernel metadata mismatch: n=%ld msg_flags=0x%x magic=0x%08x type=%u sid=%u seq=%u flags=0x%x rcv_sid=%u ppid=0x%08x context=0x%08x rcv_flags=0x%x payload_ok=%d\n",
                        (long)n, msg.msg_flags, ntohl(magic), data[5], sid, seq,
                        flags, ri->rcv_sid, ntohl(ri->rcv_ppid), ri->rcv_context,
                        ri->rcv_flags,
                        memcmp(data + 12, "SCTPTEST", 8) == 0);
                goto out;
            }
            if ((seen_sequences & (uint16_t)(1U << seq)) != 0) {
                fprintf(stderr, "duplicate feature sequence %u\n", seq);
                goto out;
            }
            seen_sequences |= (uint16_t)(1U << seq);
            if (seq < FEATURE_ORDERED_COUNT &&
                seq / 4 != next_ordered[sid]++) {
                fprintf(stderr, "ordered stream %u delivered out of order\n", sid);
                goto out;
            }
        }
        data[5] = 2;
        {
            char send_control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
            struct iovec siov;
            struct msghdr smsg;
            struct cmsghdr *scm;
            struct sctp_sndinfo *snd;
            memset(&smsg, 0, sizeof(smsg));
            memset(send_control, 0, sizeof(send_control));
            siov.iov_base = data;
            siov.iov_len = (size_t)n;
            smsg.msg_iov = &siov;
            smsg.msg_iovlen = 1;
            smsg.msg_control = send_control;
            smsg.msg_controllen = sizeof(send_control);
            scm = CMSG_FIRSTHDR(&smsg);
            scm->cmsg_level = IPPROTO_SCTP;
            scm->cmsg_type = SCTP_SNDINFO;
            scm->cmsg_len = CMSG_LEN(sizeof(struct sctp_sndinfo));
            snd = (struct sctp_sndinfo *)CMSG_DATA(scm);
            memset(snd, 0, sizeof(*snd));
            snd->snd_sid = sid;
            snd->snd_flags = flags ? SCTP_UNORDERED : 0;
            snd->snd_ppid = ri->rcv_ppid;
            if (sendmsg(conn, &smsg, 0) != n) {
                perror("feature sendmsg"); goto out;
            }
        }
    }
    if (seen_sequences != (uint16_t)((1U << FEATURE_COUNT) - 1U)) {
        fprintf(stderr, "feature sequence coverage incomplete: mask=0x%x\n",
                seen_sequences);
        goto out;
    }
    if (test_idata_data) {
    {
        uint8_t *large[LARGE_COUNT] = {NULL, NULL};
        int fragments;
        unsigned int j;

        for (j = 0; j < LARGE_COUNT; j++) {
            large[j] = (uint8_t *)malloc(LARGE_SIZE);
            if (large[j] == NULL) {
                perror("malloc kernel I-DATA message");
                while (j > 0) free(large[--j]);
                goto out;
            }
        }
        fprintf(stderr, "kernel waiting for I-DATA messages on streams %u and %u\n",
                (unsigned int)LARGE_STREAM_0,
                (unsigned int)LARGE_STREAM_1);
        fragments = feature_receive_large_pair(conn, large, interleaving_policy);
        if (fragments < 4) {
            fprintf(stderr, "kernel I-DATA receive fragmentation test failed\n");
            for (j = 0; j < LARGE_COUNT; j++) free(large[j]);
            goto out;
        }

        if (feature_send_large_pair(conn, control_fd, large) < 0) {
            fprintf(stderr, "kernel I-DATA echo fragmentation test failed\n");
            for (j = 0; j < LARGE_COUNT; j++) free(large[j]);
            goto out;
        }
        printf("PASS kernel I-DATA: two %u-byte messages reassembled from %d partial deliveries (interleaving-policy=%d)\n",
               (unsigned int)LARGE_SIZE, fragments, interleaving_policy);
        for (j = 0; j < LARGE_COUNT; j++) free(large[j]);
    }
    } else if (enable_idata) {
        puts("SKIP kernel I-DATA data exchange: Linux I-DATA FSN compatibility limitation; negotiation-only scenario.");
    }
    if (test_stream_add && feature_wait_for_added_stream(conn) < 0) goto out;
    if (test_kernel_reset && feature_kernel_stream_reset(conn) < 0) goto out;
    if (test_client_reset && feature_client_stream_reset(conn, control_fd, family, remote_udp) < 0) goto out;
    if (test_pr_sctp && feature_receive_pr_sctp(conn) < 0) goto out;
    for (;;) {
        char discard[128];
        ssize_t n = recv(conn, discard, sizeof(discard), 0);
        if (n == 0) break;
        if (n > 0 && test_pr_sctp) {
            fprintf(stderr, "unexpected application message after PR-SCTP successor (length=%ld)\n",
                    (long)n);
            goto out;
        }
        if (n < 0) {
            if (errno == EINTR) continue;
#if defined(__linux__)
            if (errno == ENOTCONN) break;
#endif
            perror("feature peer shutdown"); goto out;
        }
    }
    /* The kernel automatically acknowledges the peer's orderly SHUTDOWN. */
    puts("PASS kernel multistream ordering, metadata and message boundaries verified");
    result = 0;
out:
    if (conn >= 0) close(conn);
    if (control_fd >= 0) close(control_fd);
    if (listener >= 0) close(listener);
    return result;
}

int
main(int argc, char *argv[])
{
    int family;
    uint16_t sctp_port, remote_udp_port;

    if (argc == 5 && strcmp(argv[1], "--feature-addip") == 0) {
        if (strcmp(argv[2], "--ip4") != 0 ||
            parse_port(argv[3], &sctp_port) != 0 ||
            parse_port(argv[4], &remote_udp_port) != 0) {
            fprintf(stderr, "Usage: %s --feature-addip --ip4 sctp-port remote-udp-port\\n", argv[0]);
            return (2);
        }
        return (serve_addip(sctp_port, remote_udp_port));
    }
    if (argc == 5 &&
        (strcmp(argv[1], "--feature-one-to-many") == 0 ||
         strcmp(argv[1], "--feature-idata") == 0 ||
         strcmp(argv[1], "--feature-idata-skip") == 0 ||
         strcmp(argv[1], "--feature-idata-fcfs") == 0 ||
         strcmp(argv[1], "--feature-idata-priority") == 0 ||
         strcmp(argv[1], "--feature-reconfig") == 0 ||
         strcmp(argv[1], "--feature-stream-add") == 0 ||
         strcmp(argv[1], "--feature-kernel-reset") == 0 ||
         strcmp(argv[1], "--feature-client-reset") == 0 ||
         strcmp(argv[1], "--feature-auth") == 0 ||
         strcmp(argv[1], "--feature-pr-sctp") == 0)) {
        int test_pr_sctp = strcmp(argv[1], "--feature-pr-sctp") == 0;
        if (strcmp(argv[1], "--feature-one-to-many") == 0) {
            if (strcmp(argv[2], "--ip4") != 0 ||
                parse_port(argv[3], &sctp_port) != 0 ||
                parse_port(argv[4], &remote_udp_port) != 0) {
                fprintf(stderr, "Usage: %s --feature-one-to-many --ip4 sctp-port remote-udp-port\\n", argv[0]);
                return (2);
            }
            return (serve_one_to_many(sctp_port, remote_udp_port));
        }
        int enable_idata = strcmp(argv[1], "--feature-idata") == 0 ||
                           strcmp(argv[1], "--feature-idata-skip") == 0 ||
                           strcmp(argv[1], "--feature-idata-fcfs") == 0 ||
                           strcmp(argv[1], "--feature-idata-priority") == 0;
        int test_idata_data = strcmp(argv[1], "--feature-idata") == 0 ||
                              strcmp(argv[1], "--feature-idata-fcfs") == 0 ||
                              strcmp(argv[1], "--feature-idata-priority") == 0;
        int interleaving_policy =
            strcmp(argv[1], "--feature-idata-fcfs") == 0 ? -1 :
            (strcmp(argv[1], "--feature-idata-priority") == 0 ? 0 : 1);
        int test_auth = strcmp(argv[1], "--feature-auth") == 0;
        int test_stream_add = strcmp(argv[1], "--feature-stream-add") == 0;
        int test_reconfig = strcmp(argv[1], "--feature-reconfig") == 0 || test_stream_add || test_auth ||
                            strcmp(argv[1], "--feature-kernel-reset") == 0 ||
                            strcmp(argv[1], "--feature-client-reset") == 0;
        int test_kernel_reset = strcmp(argv[1], "--feature-kernel-reset") == 0 || strcmp(argv[1], "--feature-reconfig") == 0 || test_auth;
        int test_client_reset = strcmp(argv[1], "--feature-client-reset") == 0 || strcmp(argv[1], "--feature-reconfig") == 0;
        if ((strcmp(argv[2], "--ip4") != 0 && strcmp(argv[2], "--ip6") != 0) ||
            parse_port(argv[3], &sctp_port) != 0 || parse_port(argv[4], &remote_udp_port) != 0) {
            fprintf(stderr, "Usage: %s --feature-one-to-many|--feature-idata|--feature-idata-skip|--feature-idata-fcfs|--feature-idata-priority|--feature-reconfig|--feature-stream-add|--feature-kernel-reset|--feature-client-reset|--feature-auth|--feature-pr-sctp --ip4|--ip6 sctp-port remote-udp-port\n", argv[0]); return (2);
        }
        family = strcmp(argv[2], "--ip4") == 0 ? AF_INET : AF_INET6;
        return (serve_feature(family, sctp_port, remote_udp_port, enable_idata, test_idata_data, interleaving_policy, test_reconfig, test_stream_add, test_kernel_reset, test_client_reset, test_auth, test_pr_sctp));
    }
    if (argc != 4 ||
        (strcmp(argv[1], "--ip4") != 0 && strcmp(argv[1], "--ip6") != 0) ||
        parse_port(argv[2], &sctp_port) != 0 ||
        parse_port(argv[3], &remote_udp_port) != 0) {
        fprintf(stderr,
                "Usage: %s --ip4|--ip6 sctp-port remote-udp-port\n",
                argv[0]);
        return (2);
    }

    family = strcmp(argv[1], "--ip4") == 0 ? AF_INET : AF_INET6;
    return (serve(family, sctp_port, remote_udp_port));
}
