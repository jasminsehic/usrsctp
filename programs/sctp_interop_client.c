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
#include <pthread.h>
#include <sys/time.h>
#include <usrsctp.h>
#include "programs_helper.h"

#define ORDERED_COUNT 8
#define UNORDERED_COUNT 4
#define COUNT (ORDERED_COUNT + UNORDERED_COUNT)
#define MAGIC 0x53544350U
#define HEADER 12
#define SIZE 20
#define CLIENT_CONTEXT 0x13579bdfU
#define LARGE_SIZE (64U * 1024U)
#define LARGE_COUNT 2
#define LARGE_STREAM_0 2
#define LARGE_STREAM_1 3
#define LARGE_SEQUENCE_0 12
#define LARGE_SEQUENCE_1 13
#define PARTIAL_DELIVERY_POINT 4096


struct raw_transport {
    int fd;
    struct sockaddr_storage peer;
    socklen_t peer_length;
    uint16_t peer_sctp_port;
    volatile int running;
    pthread_t thread;
    int thread_started;
    int registered;
};

static struct raw_transport raw;

static int
raw_conn_output(void *address, void *buffer, size_t length,
                uint8_t tos, uint8_t set_df)
{
    ssize_t sent;
    char *dump_buffer;
    uint16_t source_port, destination_port;

    (void)tos;
    (void)set_df;
    if (address != (void *)&raw.fd) {
        return (EINVAL);
    }
    if (length >= 12) {
        memcpy(&source_port, buffer, sizeof(source_port));
        memcpy(&destination_port, (uint8_t *)buffer + 2, sizeof(destination_port));
        fprintf(stderr, "raw SCTP output: src=%u dst=%u length=%lu\\n",
                ntohs(source_port), ntohs(destination_port), (unsigned long)length);
    }
    dump_buffer = usrsctp_dumppacket(buffer, length, SCTP_DUMP_OUTBOUND);
    if (dump_buffer != NULL) {
        fprintf(stderr, "%s", dump_buffer);
        usrsctp_freedumpbuffer(dump_buffer);
    }
    sent = sendto(raw.fd, buffer, length, 0,
                  (struct sockaddr *)&raw.peer, raw.peer_length);
    if (sent < 0) {
        fprintf(stderr, "raw SCTP sendto failed: %s\\n", strerror(errno));
        return (errno);
    }
    if ((size_t)sent != length) {
        return (EIO);
    }
    return (0);
}

static size_t
raw_sctp_offset(const uint8_t *packet, size_t length)
{
    if (length < 12) {
        return (SIZE_MAX);
    }
    if ((packet[0] >> 4) == 4) {
        size_t offset = (size_t)(packet[0] & 0x0f) * 4;
        if (offset < 20 || offset + 12 > length ||
            packet[9] != IPPROTO_SCTP) {
            return (SIZE_MAX);
        }
        return (offset);
    }
    if ((packet[0] >> 4) == 6) {
        size_t offset = 40;
        uint8_t next;
        if (length < 52) return (SIZE_MAX);
        next = packet[6];
        while (next != IPPROTO_SCTP) {
            size_t extension_length;
            if (offset + 2 > length) return (SIZE_MAX);
            if (next == 0 || next == 43 || next == 60) {
                extension_length = ((size_t)packet[offset + 1] + 1) * 8;
            } else if (next == 44) {
                extension_length = 8;
            } else if (next == 51) {
                extension_length = ((size_t)packet[offset + 1] + 2) * 4;
            } else {
                return (SIZE_MAX);
            }
            next = packet[offset];
            offset += extension_length;
            if (offset + 12 > length) return (SIZE_MAX);
        }
        return (offset);
    }
    return (0);
}

static void *
raw_input_thread(void *argument)
{
    struct raw_transport *transport = (struct raw_transport *)argument;
    uint8_t packet[65536];

    while (transport->running) {
        struct sockaddr_storage source;
        socklen_t source_length = sizeof(source);
        ssize_t received;
        size_t offset;
        uint16_t source_port, destination_port;
    char *dump_buffer;

        memset(&source, 0, sizeof(source));
        received = recvfrom(transport->fd, packet, sizeof(packet), 0,
                           (struct sockaddr *)&source, &source_length);
        if (received < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            if (transport->running) perror("raw SCTP recvfrom");
            break;
        }
        offset = raw_sctp_offset(packet, (size_t)received);
        if (offset == SIZE_MAX || (size_t)received < offset + 12) {
            continue;
        }
        memcpy(&source_port, packet + offset, sizeof(source_port));
        if (ntohs(source_port) == transport->peer_sctp_port) {
            memcpy(&destination_port, packet + offset + 2, sizeof(destination_port));
            fprintf(stderr, "raw SCTP input: src=%u dst=%u bytes=%ld offset=%lu\\n",
                    ntohs(source_port), ntohs(destination_port),
                    (long)received, (unsigned long)offset);
            dump_buffer = usrsctp_dumppacket(packet + offset,
                                             (size_t)received - offset,
                                             SCTP_DUMP_INBOUND);
            if (dump_buffer != NULL) {
                fprintf(stderr, "%s", dump_buffer);
                usrsctp_freedumpbuffer(dump_buffer);
            }
            usrsctp_conninput((void *)&transport->fd, packet + offset,
                              (size_t)received - offset, 0);
        }
    }
    return (NULL);
}

static int
raw_transport_start(int family, const struct sockaddr_storage *peer,
                    socklen_t peer_length, uint16_t peer_port)
{
    struct timeval timeout;

    memset(&raw, 0, sizeof(raw));
    raw.fd = socket(family, SOCK_RAW, IPPROTO_SCTP);
    if (raw.fd < 0) {
        perror("raw SCTP socket");
        return (-1);
    }
    fprintf(stderr, "raw SCTP socket opened: fd=%d family=%d\\n", raw.fd, family);
    memcpy(&raw.peer, peer, peer_length);
    raw.peer_length = peer_length;
    raw.peer_sctp_port = peer_port;
    if (family == AF_INET) {
        ((struct sockaddr_in *)&raw.peer)->sin_port = 0;
    } else {
        ((struct sockaddr_in6 *)&raw.peer)->sin6_port = 0;
    }
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    if (setsockopt(raw.fd, SOL_SOCKET, SO_RCVTIMEO,
                   &timeout, sizeof(timeout)) < 0) {
        perror("raw SCTP SO_RCVTIMEO");
        close(raw.fd);
        raw.fd = -1;
        return (-1);
    }
    return (0);
}

static int
raw_transport_run(void)
{
    int rc;

    usrsctp_register_address((void *)&raw.fd);
    raw.registered = 1;
    raw.running = 1;
    rc = pthread_create(&raw.thread, NULL, raw_input_thread, &raw);
    if (rc != 0) {
        fprintf(stderr, "pthread_create raw SCTP input: %s\n", strerror(rc));
        raw.running = 0;
        usrsctp_deregister_address((void *)&raw.fd);
        raw.registered = 0;
        return (-1);
    }
    raw.thread_started = 1;
    return (0);
}

static void
raw_transport_stop(void)
{
    if (raw.thread_started) {
        raw.running = 0;
        (void)pthread_join(raw.thread, NULL);
        raw.thread_started = 0;
    }
    if (raw.registered) {
        usrsctp_deregister_address((void *)&raw.fd);
        raw.registered = 0;
    }
    if (raw.fd >= 0) {
        close(raw.fd);
        raw.fd = -1;
    }
}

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
optional_port_value(const char *s, uint16_t *p)
{
    if (strcmp(s, "0") == 0) {
        *p = 0;
        return 0;
    }
    return port_value(s, p);
}


static uint16_t
large_stream(unsigned int index)
{
    return index == 0 ? LARGE_STREAM_0 : LARGE_STREAM_1;
}

static uint16_t
large_sequence(unsigned int index)
{
    return index == 0 ? LARGE_SEQUENCE_0 : LARGE_SEQUENCE_1;
}

static uint8_t
large_body_byte(size_t offset, uint16_t sequence)
{
    return (uint8_t)((offset * 31U + 7U + sequence * 13U) & 0xffU);
}

static void
make_large_message(uint8_t *data, uint8_t type, unsigned int index)
{
    size_t i;
    uint16_t sid = large_stream(index);
    uint16_t seq = large_sequence(index);

    make_message(data, type, sid, seq, 0);
    for (i = SIZE; i < LARGE_SIZE; i++) {
        data[i] = large_body_byte(i, seq);
    }
}

static int
validate_large_message(const uint8_t *data, uint8_t type, unsigned int index)
{
    uint32_t magic;
    uint16_t value;
    uint16_t seq = large_sequence(index);
    size_t i;

    memcpy(&magic, data, 4);
    if (ntohl(magic) != MAGIC || data[4] != 1 || data[5] != type ||
        memcmp(data + HEADER, "SCTPTEST", 8) != 0) {
        return -1;
    }
    memcpy(&value, data + 6, 2);
    if (ntohs(value) != large_stream(index)) return -1;
    memcpy(&value, data + 8, 2);
    if (ntohs(value) != seq) return -1;
    memcpy(&value, data + 10, 2);
    if (ntohs(value) != 0) return -1;
    for (i = SIZE; i < LARGE_SIZE; i++) {
        if (data[i] != large_body_byte(i, seq)) return -1;
    }
    return 0;
}

static int
read_large_pair(struct socket *s, uint8_t *data[LARGE_COUNT], int association_up)
{
    size_t offsets[LARGE_COUNT] = {0, 0};
    unsigned int fragments[LARGE_COUNT] = {0, 0};
    int seen[LARGE_COUNT] = {0, 0};
    int complete[LARGE_COUNT] = {0, 0};
    int interleaved = 0;
    unsigned int total_fragments = 0;

    while (!complete[0] || !complete[1]) {
        uint8_t chunk[PARTIAL_DELIVERY_POINT];
        struct sctp_rcvinfo ri;
        socklen_t info_length = sizeof(ri);
        unsigned int info_type = SCTP_RECVV_RCVINFO;
        int message_flags = 0;
        ssize_t length;
        int index;

        memset(&ri, 0, sizeof(ri));
        length = usrsctp_recvv(s, chunk, sizeof(chunk), NULL, NULL, &ri,
                               &info_length, &info_type, &message_flags);
        if (length <= 0) {
            if (length < 0) perror("usrsctp_recvv I-DATA fragments");
            else fprintf(stderr, "EOF during I-DATA message pair\n");
            return -1;
        }
        if (message_flags & MSG_NOTIFICATION) {
            union sctp_notification *notification = (union sctp_notification *)chunk;
            fprintf(stderr, "notification while receiving I-DATA: type=%u length=%ld\\n",
                    (unsigned int)notification->sn_header.sn_type, (long)length);
            return -1;
        }
        if (!association_up || info_type != SCTP_RECVV_RCVINFO ||
            ri.rcv_ppid != htonl(MAGIC) || ri.rcv_context != CLIENT_CONTEXT ||
            (ri.rcv_flags & SCTP_UNORDERED)) {
            fprintf(stderr, "I-DATA metadata mismatch: info=%u flags=0x%x sid=%u ppid=0x%x context=0x%x rcvflags=0x%x length=%ld\\n",
                    info_type, message_flags, ri.rcv_sid, ntohl(ri.rcv_ppid),
                    ri.rcv_context, ri.rcv_flags, (long)length);
            return -1;
        }
        if (ri.rcv_sid == LARGE_STREAM_0) index = 0;
        else if (ri.rcv_sid == LARGE_STREAM_1) index = 1;
        else {
            fprintf(stderr, "unexpected stream %u during I-DATA pair\n", ri.rcv_sid);
            return -1;
        }
        if (complete[index] || offsets[index] + (size_t)length > LARGE_SIZE) {
            fprintf(stderr, "duplicate or oversized I-DATA fragment\n");
            return -1;
        }
        memcpy(data[index] + offsets[index], chunk, (size_t)length);
        offsets[index] += (size_t)length;
        fragments[index]++;
        total_fragments++;
        seen[index] = 1;
        if (seen[0] && seen[1] && !complete[0] && !complete[1]) {
            interleaved = 1;
        }
        if (message_flags & MSG_EOR) {
            complete[index] = 1;
            if (offsets[index] != LARGE_SIZE) {
                fprintf(stderr, "I-DATA message ended at the wrong length\n");
                return -1;
            }
        } else if (offsets[index] == LARGE_SIZE) {
            fprintf(stderr, "I-DATA message reached expected length without MSG_EOR\n");
            return -1;
        }
    }
    {
        int valid0 = validate_large_message(data[0], 2, 0);
        int valid1 = validate_large_message(data[1], 2, 1);
        if (valid0 != 0 || valid1 != 0) {
            fprintf(stderr, "I-DATA reassembly: interleaved=%d seen=%d/%d complete=%d/%d offsets=%lu/%lu fragments=%u/%u valid=%d/%d\\n",
                    interleaved, seen[0], seen[1], complete[0], complete[1],
                    (unsigned long)offsets[0], (unsigned long)offsets[1],
                    fragments[0], fragments[1], valid0, valid1);
            return -1;
        }
        fprintf(stderr, "I-DATA echo delivery: interleaved=%d fragments=%u/%u\\n",
                interleaved, fragments[0], fragments[1]);
    }
    return (int)total_fragments;
}

static int
read_data_message(struct socket *s, uint8_t *data, size_t capacity,
                  struct sctp_rcvinfo *ri, int *association_up,
                  int *interleaving_supported)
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
            {
                size_t j;
                size_t info_size = (size_t)length - sizeof(struct sctp_assoc_change);
                *interleaving_supported = 0;
                for (j = 0; j < info_size; j++) {
                    if (notification->sn_assoc_change.sac_info[j] ==
                        SCTP_ASSOC_SUPPORTS_INTERLEAVING) {
                        *interleaving_supported = 1;
                    }
                }
                fprintf(stderr, "association change: state=%u outbound=%u inbound=%u I-DATA=%d sac_info=",
                        (unsigned int)notification->sn_assoc_change.sac_state,
                        (unsigned int)notification->sn_assoc_change.sac_outbound_streams,
                        (unsigned int)notification->sn_assoc_change.sac_inbound_streams,
                        *interleaving_supported);
                for (j = 0; j < info_size; j++) {
                    fprintf(stderr, "%02x", notification->sn_assoc_change.sac_info[j]);
                }
                fprintf(stderr, "\\n");
            }
            if (notification->sn_assoc_change.sac_state != SCTP_COMM_UP ||
                !*interleaving_supported) {
                fprintf(stderr, "association did not negotiate RFC 8260 I-DATA\\n");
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
    int interleaving_supported = 0;
    uint8_t *large_out[LARGE_COUNT] = {NULL, NULL};
    uint8_t *large_in[LARGE_COUNT] = {NULL, NULL};
    int rc = 1;
    int stack_initialized = 0;
    int raw_mode = local_udp == 0;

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
    if (raw_mode) {
        if (raw_transport_start(peer.ss_family, &peer, peerlen, port) < 0) {
            goto out;
        }
        usrsctp_init(0, raw_conn_output, debug_printf_stack);
    } else {
        usrsctp_init(local_udp, NULL, debug_printf_stack);
    }
    stack_initialized = 1;
    usrsctp_sysctl_set_sctp_blackhole(2);
    usrsctp_sysctl_set_sctp_no_csum_on_loopback(0);
    if (raw_mode && raw_transport_run() < 0) {
        goto out;
    }
    s = usrsctp_socket(raw_mode ? AF_CONN : peer.ss_family, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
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
    {
        int partial_point = PARTIAL_DELIVERY_POINT;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT,
                               &partial_point, sizeof(partial_point)) < 0) {
            perror("SCTP_PARTIAL_DELIVERY_POINT");
            goto out;
        }
    }
    {
        struct sctp_assoc_value option;
        int interleave = 2;

        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_FRAGMENT_INTERLEAVE,
                               &interleave, sizeof(interleave)) < 0) {
            perror("SCTP_FRAGMENT_INTERLEAVE");
            goto out;
        }
        option.assoc_id = SCTP_FUTURE_ASSOC;
        option.assoc_value = 1;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INTERLEAVING_SUPPORTED,
                               &option, sizeof(option)) < 0) {
            perror("SCTP_INTERLEAVING_SUPPORTED");
            goto out;
        }
        option.assoc_value = 2; /* SCTP_SS_ROUND_ROBIN_PACKET */
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PLUGGABLE_SS,
                               &option, sizeof(option)) < 0) {
            perror("SCTP_PLUGGABLE_SS round-robin-packet");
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
    if (remote_udp != 0) {
        memset(&enc, 0, sizeof(enc));
        enc.sue_address.ss_family = peer.ss_family;
        enc.sue_port = htons(remote_udp);
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                               &enc, sizeof(enc)) < 0) {
            perror("SCTP_REMOTE_UDP_ENCAPS_PORT");
            goto out;
        }
    }
    if (raw_mode) {
        struct sockaddr_conn local_conn;
        struct sockaddr_conn remote_conn;

        memset(&local_conn, 0, sizeof(local_conn));
#ifdef HAVE_SCONN_LEN
        local_conn.sconn_len = sizeof(local_conn);
#endif
        local_conn.sconn_family = AF_CONN;
        local_conn.sconn_port = htons((uint16_t)(port + 2));
        local_conn.sconn_addr = (void *)&raw.fd;
        if (usrsctp_bind(s, (struct sockaddr *)&local_conn, sizeof(local_conn)) < 0) {
            perror("usrsctp_bind AF_CONN raw transport");
            goto out;
        }
        memset(&remote_conn, 0, sizeof(remote_conn));
#ifdef HAVE_SCONN_LEN
        remote_conn.sconn_len = sizeof(remote_conn);
#endif
        remote_conn.sconn_family = AF_CONN;
        remote_conn.sconn_port = htons(port);
        remote_conn.sconn_addr = (void *)&raw.fd;
        if (usrsctp_connect(s, (struct sockaddr *)&remote_conn, sizeof(remote_conn)) < 0) {
            perror("usrsctp_connect AF_CONN raw transport");
            goto out;
        }
    } else if (usrsctp_connect(s, (struct sockaddr *)&peer, peerlen) < 0) {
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

    for (i = 0; i < LARGE_COUNT; i++) {
        struct sctp_sndinfo si;

        large_out[i] = (uint8_t *)malloc(LARGE_SIZE);
        large_in[i] = (uint8_t *)malloc(LARGE_SIZE);
        if (large_out[i] == NULL || large_in[i] == NULL) {
            perror("malloc I-DATA message");
            goto out;
        }
        make_large_message(large_out[i], 1, i);
        memset(&si, 0, sizeof(si));
        si.snd_sid = large_stream(i);
        si.snd_ppid = htonl(MAGIC);
        si.snd_context = 0xabcdef01U + i;
        if (usrsctp_sendv(s, large_out[i], LARGE_SIZE, NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) != (ssize_t)LARGE_SIZE) {
            perror("usrsctp_sendv I-DATA message");
            goto out;
        }
        fprintf(stderr, "queued I-DATA message stream=%u sequence=%u bytes=%u\\n",
                si.snd_sid, large_sequence(i), (unsigned int)LARGE_SIZE);
    }

    for (i = 0; i < COUNT; i++) {
        uint8_t msg[128];
        struct sctp_rcvinfo ri;
        int length = read_data_message(s, msg, sizeof(msg), &ri, &association_up, &interleaving_supported);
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
    if (!interleaving_supported) { fprintf(stderr, "missing I-DATA negotiation\\n"); goto out; }
    if (seen != (uint16_t)((1U << COUNT) - 1)) {
        fprintf(stderr, "not all SCTP responses were received\n");
        goto out;
    }

    {
        int fragments = read_large_pair(s, large_in, association_up);
        if (fragments < 4) {
            fprintf(stderr, "I-DATA messages were not partially delivered\n");
            goto out;
        }
        printf("PASS fragmentation/I-DATA: two %u-byte messages reassembled from %d partial-delivery reads\\n",
               (unsigned int)LARGE_SIZE, fragments);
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
    for (i = 0; i < LARGE_COUNT; i++) { free(large_out[i]); free(large_in[i]); }
    if (s != NULL) {
        usrsctp_close(s);
    }
    if (raw_mode) {
        raw_transport_stop();
    }
    if (stack_initialized) {
        while (usrsctp_finish() != 0) {
            sleep(1);
        }
    }
    return rc;
}

int
main(int argc, char **argv)
{
    uint16_t port, local_udp, remote_udp;

    if (argc != 5 || port_value(argv[2], &port) ||
        optional_port_value(argv[3], &local_udp) || optional_port_value(argv[4], &remote_udp)) {
        fprintf(stderr, "Usage: %s address sctp-port local-udp-port remote-udp-port (use 0 0 for raw SCTP)\n", argv[0]);
        return 2;
    }
    return run(argv[1], port, local_udp, remote_udp);
}
