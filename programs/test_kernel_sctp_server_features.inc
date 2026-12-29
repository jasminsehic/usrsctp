#define FEATURE_ORDERED_COUNT 8
#define FEATURE_UNORDERED_COUNT 4
#define FEATURE_COUNT (FEATURE_ORDERED_COUNT + FEATURE_UNORDERED_COUNT)
#define FEATURE_MAGIC 0x53544350U
#define FEATURE_SIZE 20
#define SERVER_CONTEXT 0x2468ace0U
#define LARGE_SIZE (128U * 1024U)
#define LARGE_STREAM 2
#define LARGE_SEQUENCE 12
#define PARTIAL_DELIVERY_POINT 4096


static uint8_t
feature_large_body_byte(size_t offset)
{
    return (uint8_t)((offset * 31U + 7U) & 0xffU);
}

static int
feature_validate_large(const uint8_t *data, uint8_t type)
{
    uint32_t magic;
    uint16_t value;
    size_t i;

    memcpy(&magic, data, 4);
    if (ntohl(magic) != FEATURE_MAGIC || data[4] != 1 || data[5] != type ||
        memcmp(data + 12, "SCTPTEST", 8) != 0) {
        return (-1);
    }
    memcpy(&value, data + 6, 2);
    if (ntohs(value) != LARGE_STREAM) return (-1);
    memcpy(&value, data + 8, 2);
    if (ntohs(value) != LARGE_SEQUENCE) return (-1);
    memcpy(&value, data + 10, 2);
    if (ntohs(value) != 0) return (-1);
    for (i = FEATURE_SIZE; i < LARGE_SIZE; i++) {
        if (data[i] != feature_large_body_byte(i)) return (-1);
    }
    return (0);
}

static int
feature_receive_large(int fd, uint8_t *data)
{
    size_t offset = 0;
    unsigned int fragments = 0;
    int complete = 0;
    struct sctp_rcvinfo first_info;
    int have_info = 0;

    memset(&first_info, 0, sizeof(first_info));
    while (!complete) {
        uint8_t chunk[PARTIAL_DELIVERY_POINT];
        char control[CMSG_SPACE(sizeof(struct sctp_rcvinfo))];
        struct iovec iov;
        struct msghdr msg;
        struct cmsghdr *cm;
        struct sctp_rcvinfo *ri = NULL;
        ssize_t length;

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
            perror("feature recvmsg large message");
            return (-1);
        }
        if (length == 0 || offset + (size_t)length > LARGE_SIZE) {
            fprintf(stderr, "large SCTP message ended early or exceeded expected size\n");
            return (-1);
        }
        for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
            if (cm->cmsg_level == IPPROTO_SCTP && cm->cmsg_type == SCTP_RCVINFO &&
                cm->cmsg_len >= CMSG_LEN(sizeof(struct sctp_rcvinfo))) {
                ri = (struct sctp_rcvinfo *)CMSG_DATA(cm);
                break;
            }
        }
        if (offset == 0) {
            if (ri == NULL || ri->rcv_sid != LARGE_STREAM ||
                ri->rcv_ppid != htonl(FEATURE_MAGIC) ||
                ri->rcv_context != SERVER_CONTEXT ||
                (ri->rcv_flags & SCTP_UNORDERED)) {
                fprintf(stderr, "large SCTP message receive metadata mismatch\n");
                return (-1);
            }
            first_info = *ri;
            have_info = 1;
        } else if (ri != NULL &&
                   (ri->rcv_sid != first_info.rcv_sid ||
                    ri->rcv_ppid != first_info.rcv_ppid ||
                    ri->rcv_context != first_info.rcv_context)) {
            fprintf(stderr, "large SCTP message metadata changed between partial deliveries\n");
            return (-1);
        }
        memcpy(data + offset, chunk, (size_t)length);
        offset += (size_t)length;
        fragments++;
        complete = (msg.msg_flags & MSG_EOR) != 0;
        if (!complete && offset == LARGE_SIZE) {
            fprintf(stderr, "large SCTP message reached expected length without MSG_EOR\n");
            return (-1);
        }
    }
    if (!have_info || offset != LARGE_SIZE || fragments < 2 ||
        feature_validate_large(data, 1) != 0) {
        fprintf(stderr, "large SCTP message reassembly or payload validation failed\n");
        return (-1);
    }
    return ((int)fragments);
}

static int
feature_send_large(int fd, uint8_t *data)
{
    char control[CMSG_SPACE(sizeof(struct sctp_sndinfo))];
    struct iovec iov;
    struct msghdr msg;
    struct cmsghdr *cm;
    struct sctp_sndinfo *snd;

    data[5] = 2;
    memset(&msg, 0, sizeof(msg));
    memset(control, 0, sizeof(control));
    iov.iov_base = data;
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
    snd->snd_sid = LARGE_STREAM;
    snd->snd_ppid = htonl(FEATURE_MAGIC);
    return (sendmsg(fd, &msg, 0) == (ssize_t)LARGE_SIZE ? 0 : -1);
}

static int
serve_feature(int family, uint16_t port, uint16_t remote_udp)
{
    int listener = -1, conn = -1, result = 1, reuse = 1;
    unsigned int i;
    unsigned int next_ordered[4] = {0, 0, 0, 0};
    struct sctp_assoc_value receive_context;

    (void)remote_udp;

    listener = socket(family, SOCK_STREAM, IPPROTO_SCTP);
    if (listener < 0) { perror("feature socket"); goto out; }
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        set_receive_timeout(listener) < 0) {
        perror("feature listener options"); goto out;
    }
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
    printf("READY feature=multistream family=%s sctp_port=%u\n",
           family == AF_INET ? "IPv4" : "IPv6", (unsigned int)port);
    fflush(stdout);
    conn = accept(listener, NULL, NULL);
    if (conn < 0) { perror("feature accept"); goto out; }
    if (set_receive_timeout(conn) < 0) { perror("feature accepted timeout"); goto out; }
#if defined(__FreeBSD__)
    if (set_remote_encapsulation(conn, family, remote_udp, 0) < 0) {
        perror("feature accepted encapsulation"); goto out;
    }
#endif
    {
        int on = 1;
        if (setsockopt(conn, IPPROTO_SCTP, SCTP_RECVRCVINFO, &on, sizeof(on)) < 0) {
            perror("SCTP_RECVRCVINFO"); goto out;
        }
    }
    receive_context.assoc_id = SCTP_CURRENT_ASSOC;
    receive_context.assoc_value = SERVER_CONTEXT;
    if (setsockopt(conn, IPPROTO_SCTP, SCTP_CONTEXT,
                    &receive_context, sizeof(receive_context)) < 0) {
        perror("SCTP_CONTEXT"); goto out;
    }
    {
        int partial_point = PARTIAL_DELIVERY_POINT;
        if (setsockopt(conn, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT,
                       &partial_point, sizeof(partial_point)) < 0) {
            perror("SCTP_PARTIAL_DELIVERY_POINT"); goto out;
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
                fprintf(stderr, "kernel receive metadata or payload mismatch\n");
                goto out;
            }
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
    {
        uint8_t *large = (uint8_t *)malloc(LARGE_SIZE);
        int fragments;

        if (large == NULL) { perror("malloc large kernel message"); goto out; }
        fragments = feature_receive_large(conn, large);
        if (fragments < 2 || feature_send_large(conn, large) < 0) {
            fprintf(stderr, "kernel large-message fragmentation test failed\\n");
            free(large);
            goto out;
        }
        printf("PASS kernel fragmentation: %u-byte message received in %d partial deliveries\\n",
               (unsigned int)LARGE_SIZE, fragments);
        free(large);
    }
    for (;;) {
        char discard[128];
        ssize_t n = recv(conn, discard, sizeof(discard), 0);
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
#if defined(__linux__)
            if (errno == ENOTCONN) break;
#endif
            perror("feature peer shutdown"); goto out;
        }
    }
    if (shutdown(conn, SHUT_WR) < 0) {
        perror("feature shutdown response");
        goto out;
    }
    puts("PASS kernel multistream ordering, metadata and message boundaries verified");
    result = 0;
out:
    if (conn >= 0) close(conn);
    if (listener >= 0) close(listener);
    return result;
}
