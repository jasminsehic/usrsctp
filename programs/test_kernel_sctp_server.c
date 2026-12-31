/*
 * Native kernel SCTP peer for the userspace interoperability tests.
 *
 * Usage: test_kernel_sctp_server --ip4|--ip6 sctp-port remote-udp-port
 */

#define _POSIX_C_SOURCE 200809L

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>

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

#include "test_kernel_sctp_server_features.inc"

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
