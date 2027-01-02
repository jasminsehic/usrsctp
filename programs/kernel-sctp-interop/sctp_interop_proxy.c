/* SPDX-License-Identifier: BSD-3-Clause
 *
 * UDP proxy for native-kernel SCTP interoperability tests.
 * Forwards SCTP-over-UDP traffic and applies packet loss/delay profiles
 * used to verify SCTP-AUTH and PR-SCTP behavior.
 */
#define _POSIX_C_SOURCE 200809L /* Expose POSIX.1-2008 interfaces such as nanosleep(). */

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>

#define SCTP_COMMON_HEADER_LENGTH 12
#define SCTP_DATA_CHUNK 0
#define SCTP_I_DATA_CHUNK 64
#define SCTP_FORWARD_TSN_CHUNK 192
#define SCTP_I_FORWARD_TSN_CHUNK 194
#define SCTP_AUTH_CHUNK 15

static volatile sig_atomic_t stopping;

static void
stop_proxy(int signal_number)
{
	(void)signal_number;
	stopping = 1;
}

static int
parse_port(const char *text, uint16_t *port)
{
	char *end;
	unsigned long value;

	errno = 0;
	value = strtoul(text, &end, 10);
	if (errno != 0 || *text == '\0' || *end != '\0' ||
	    value == 0 || value > 65535) {
		return (-1);
	}
	*port = (uint16_t)value;
	return (0);
}

static int
parse_u32(const char *text, uint32_t *value)
{
	char *end;
	unsigned long parsed;

	errno = 0;
	parsed = strtoul(text, &end, 0);
	if (errno != 0 || *text == '\0' || *end != '\0' ||
	    parsed > UINT32_MAX) {
		return (-1);
	}
	*value = (uint32_t)parsed;
	return (0);
}

static uint16_t
sockaddr_port(const struct sockaddr *address)
{
	if (address->sa_family == AF_INET) {
		return (ntohs(((const struct sockaddr_in *)address)->sin_port));
	}
	if (address->sa_family == AF_INET6) {
		return (ntohs(((const struct sockaddr_in6 *)address)->sin6_port));
	}
	return (0);
}

static int
inspect_sctp_packet(const uint8_t *packet, size_t length, uint32_t pr_ppid,
                    int *has_data, int *has_pr_data, int *has_forward_tsn, int *has_auth)
{
	size_t offset;

	*has_data = 0;
	*has_pr_data = 0;
	*has_forward_tsn = 0;
	*has_auth = 0;
	if (length < SCTP_COMMON_HEADER_LENGTH) {
		return (0);
	}
	offset = SCTP_COMMON_HEADER_LENGTH;
	while (offset + 4 <= length) {
		uint16_t chunk_length;
		uint8_t chunk_type;

		chunk_type = packet[offset];
		memcpy(&chunk_length, packet + offset + 2, sizeof(chunk_length));
		chunk_length = ntohs(chunk_length);
		if (chunk_length < 4 || chunk_length > length - offset) {
			return (-1);
		}
		if (chunk_type == SCTP_DATA_CHUNK || chunk_type == SCTP_I_DATA_CHUNK) {
			*has_data = 1;
			if (chunk_type == SCTP_DATA_CHUNK && chunk_length >= 16) {
				uint32_t ppid;
				memcpy(&ppid, packet + offset + 12, sizeof(ppid));
				if (ntohl(ppid) == pr_ppid) {
					*has_pr_data = 1;
				}
			}
		} else if (chunk_type == SCTP_AUTH_CHUNK) {
			*has_auth = 1;
		} else if (chunk_type == SCTP_FORWARD_TSN_CHUNK ||
		           chunk_type == SCTP_I_FORWARD_TSN_CHUNK) {
			*has_forward_tsn = 1;
		}
		offset += ((size_t)chunk_length + 3U) & ~(size_t)3U;
	}
	return (0);
}

static int
forward_packet(int fd, const uint8_t *packet, size_t length,
               const struct sockaddr *destination, socklen_t destination_length)
{
	ssize_t sent;

	sent = sendto(fd, packet, length, 0, destination, destination_length);
	if (sent < 0 || (size_t)sent != length) {
		perror("sendto");
		return (-1);
	}
	return (0);
}

static int
delay_packet(uint32_t milliseconds)
{
	struct timespec remaining;

	remaining.tv_sec = (time_t)(milliseconds / 1000U);
	remaining.tv_nsec = (long)(milliseconds % 1000U) * 1000000L;
	while (nanosleep(&remaining, &remaining) < 0) {
		if (errno == EINTR) {
			if (stopping) {
				return (-1);
			}
			continue;
		}
		return (-1);
	}
	return (0);
}

int
main(int argc, char **argv)
{
	struct addrinfo hints, *local_results = NULL, *server_results = NULL, *ai;
	struct sockaddr_storage server_address, client_address;
	socklen_t server_address_length = 0, client_address_length = 0;
	uint8_t packet[65536];
	uint16_t listen_port, server_port, client_port;
	uint32_t pr_ppid, delay_ms = 0, drop_every = 0, drop_count = 0;
	int family, fd = -1, reuse = 1, client_known = 0;
	int pr_seen = 0, forward_tsn_seen = 0, auth_mode = 0;
	int auth_seen_client = 0, auth_seen_server = 0;
	unsigned long dropped_pr = 0, dropped_data = 0, forwarded = 0;
	unsigned long profile_dropped = 0, data_packets_seen = 0, delayed_packets = 0;
	int argi;

	if (argc < 8 ||
	    (strcmp(argv[1], "--ip4") != 0 && strcmp(argv[1], "--ip6") != 0) ||
	    parse_port(argv[3], &listen_port) != 0 ||
	    parse_port(argv[5], &server_port) != 0 ||
	    parse_port(argv[6], &client_port) != 0 ||
	    parse_u32(argv[7], &pr_ppid) != 0) {
		fprintf(stderr, "Usage: %s --ip4|--ip6 listen-address listen-port server-address server-port client-port pr-ppid [--auth] [--delay-ms ms] [--drop-every n --drop-count count]\n", argv[0]);
		return (2);
	}
	for (argi = 8; argi < argc;) {
		uint32_t value;
		if (strcmp(argv[argi], "--auth") == 0) {
			auth_mode = 1;
			argi++;
		} else if (strcmp(argv[argi], "--delay-ms") == 0 &&
		           argi + 1 < argc && parse_u32(argv[argi + 1], &value) == 0 &&
		           value <= 60000U) {
			delay_ms = value;
			argi += 2;
		} else if (strcmp(argv[argi], "--drop-every") == 0 &&
		           argi + 1 < argc && parse_u32(argv[argi + 1], &value) == 0 &&
		           value > 0) {
			drop_every = value;
			argi += 2;
		} else if (strcmp(argv[argi], "--drop-count") == 0 &&
		           argi + 1 < argc && parse_u32(argv[argi + 1], &value) == 0 &&
		           value > 0) {
			drop_count = value;
			argi += 2;
		} else {
			fprintf(stderr, "invalid impairment proxy option: %s\n", argv[argi]);
			return (2);
		}
	}
	if ((drop_every == 0) != (drop_count == 0)) {
		fprintf(stderr, "--drop-every and --drop-count must be specified together\n");
		return (2);
	}
	family = strcmp(argv[1], "--ip4") == 0 ? AF_INET : AF_INET6;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = family;
	hints.ai_socktype = SOCK_DGRAM;
	hints.ai_protocol = IPPROTO_UDP;
	hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
	{
		char service[6];
		snprintf(service, sizeof(service), "%u", (unsigned int)listen_port);
		if (getaddrinfo(argv[2], service, &hints, &local_results) != 0) {
			fprintf(stderr, "invalid proxy listen address\n");
			return (2);
		}
	}
	{
		char service[6];
		snprintf(service, sizeof(service), "%u", (unsigned int)server_port);
		if (getaddrinfo(argv[4], service, &hints, &server_results) != 0) {
			fprintf(stderr, "invalid proxy server address\n");
			freeaddrinfo(local_results);
			return (2);
		}
	}
	memset(&server_address, 0, sizeof(server_address));
	for (ai = server_results; ai != NULL; ai = ai->ai_next) {
		if (ai->ai_addrlen > sizeof(server_address)) {
			continue;
		}
		memcpy(&server_address, ai->ai_addr, ai->ai_addrlen);
		server_address_length = (socklen_t)ai->ai_addrlen;
		break;
	}
	if (server_address_length == 0) {
		fprintf(stderr, "no usable proxy server address\n");
		freeaddrinfo(server_results);
		freeaddrinfo(local_results);
		return (2);
	}
	for (ai = local_results; ai != NULL; ai = ai->ai_next) {
		fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0) {
			continue;
		}
		(void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
		if (bind(fd, ai->ai_addr, (socklen_t)ai->ai_addrlen) == 0) {
			break;
		}
		close(fd);
		fd = -1;
	}
	freeaddrinfo(server_results);
	freeaddrinfo(local_results);
	if (fd < 0) {
		perror("proxy socket/bind");
		return (1);
	}
	{
		struct sigaction action;
		memset(&action, 0, sizeof(action));
		action.sa_handler = stop_proxy;
		sigemptyset(&action.sa_mask);
		action.sa_flags = 0;
		if (sigaction(SIGINT, &action, NULL) < 0 ||
		    sigaction(SIGTERM, &action, NULL) < 0) {
			perror("sigaction");
			close(fd);
			return (1);
		}
	}
	printf("READY impairment proxy listen=%s:%u server=%s:%u client-port=%u pr-ppid=0x%08x delay-ms=%u drop-every=%u drop-count=%u\n",
	       argv[2], (unsigned int)listen_port, argv[4],
	       (unsigned int)server_port, (unsigned int)client_port,
	       (unsigned int)pr_ppid, (unsigned int)delay_ms,
	       (unsigned int)drop_every, (unsigned int)drop_count);
	fflush(stdout);

	while (!stopping) {
		struct sockaddr_storage source;
		socklen_t source_length = sizeof(source);
		ssize_t received;
		uint16_t source_port;

		memset(&source, 0, sizeof(source));
		received = recvfrom(fd, packet, sizeof(packet), 0,
		                    (struct sockaddr *)&source, &source_length);
		if (received < 0) {
			if (errno == EINTR && stopping) {
				break;
			}
			if (errno == EINTR) {
				continue;
			}
			perror("recvfrom");
			break;
		}
		source_port = sockaddr_port((struct sockaddr *)&source);
		if (source_port == server_port) {
			int has_data, has_pr_data, has_forward_tsn, has_auth;
			if (inspect_sctp_packet(packet, (size_t)received, pr_ppid,
			                        &has_data, &has_pr_data, &has_forward_tsn, &has_auth) < 0) {
				fprintf(stderr, "malformed SCTP chunk framing in server datagram\n");
				continue;
			}
			if (auth_mode && has_auth) {
				auth_seen_server = 1;
				printf("AUTH chunk observed server-to-client\n");
				fflush(stdout);
			}
			if (has_data) {
				data_packets_seen++;
				if (drop_every != 0 && profile_dropped < drop_count &&
				    data_packets_seen % drop_every == 0) {
					profile_dropped++;
					printf("PROFILE DROP DATA direction=server-to-client sequence=%lu\n",
					       data_packets_seen);
					fflush(stdout);
					continue;
				}
			}
			if (!client_known) {
				fprintf(stderr, "server packet arrived before client address was learned\n");
				continue;
			}
			if (delay_ms != 0) {
				if (delay_packet(delay_ms) < 0) break;
				delayed_packets++;
			}
			if (forward_packet(fd, packet, (size_t)received,
			                   (struct sockaddr *)&client_address,
			                   client_address_length) < 0) {
				break;
			}
			forwarded++;
			continue;
		}
		if (source_port != client_port) {
			fprintf(stderr, "ignoring UDP packet from unexpected source port %u\n",
			        (unsigned int)source_port);
			continue;
		}
		memcpy(&client_address, &source, source_length);
		client_address_length = source_length;
		client_known = 1;
		{
			int has_data, has_pr_data, has_forward_tsn, has_auth;
			if (inspect_sctp_packet(packet, (size_t)received, pr_ppid,
			                        &has_data, &has_pr_data, &has_forward_tsn, &has_auth) < 0) {
				fprintf(stderr, "malformed SCTP chunk framing in UDP datagram\n");
				continue;
			}
			if (auth_mode && has_auth) {
				auth_seen_client = 1;
				printf("AUTH chunk observed client-to-server\n");
				fflush(stdout);
			}
			if (has_data) {
				data_packets_seen++;
				if (drop_every != 0 && profile_dropped < drop_count &&
				    data_packets_seen % drop_every == 0) {
					profile_dropped++;
					printf("PROFILE DROP DATA direction=client-to-server sequence=%lu\n",
					       data_packets_seen);
					fflush(stdout);
					continue;
				}
			}
			if (!auth_mode && !pr_seen && has_pr_data) {
				pr_seen = 1;
				dropped_pr++;
				printf("DROP PR-SCTP DATA ppid=0x%08x\n", (unsigned int)pr_ppid);
				fflush(stdout);
				continue;
			}
			if (!auth_mode && pr_seen && !forward_tsn_seen && has_forward_tsn) {
				forward_tsn_seen = 1;
				printf("FORWARD_TSN forwarded\n");
				fflush(stdout);
			} else if (!auth_mode && pr_seen && !forward_tsn_seen && has_data) {
				dropped_data++;
				printf("DROP DATA pending FORWARD_TSN\n");
				fflush(stdout);
				continue;
			}
		}
		if (delay_ms != 0) {
			if (delay_packet(delay_ms) < 0) break;
			delayed_packets++;
		}
		if (forward_packet(fd, packet, (size_t)received,
		                   (struct sockaddr *)&server_address,
		                   server_address_length) < 0) {
			break;
		}
		forwarded++;
	}
	printf("SUMMARY mode=%s pr_seen=%d forward_tsn_seen=%d auth_client=%d auth_server=%d dropped_pr=%lu dropped_data=%lu profile_dropped=%lu delayed_packets=%lu delay_ms=%u forwarded=%lu\n",
	       auth_mode ? "auth" : "pr-sctp", pr_seen, forward_tsn_seen,
	       auth_seen_client, auth_seen_server, dropped_pr, dropped_data,
	       profile_dropped, delayed_packets, (unsigned int)delay_ms, forwarded);
	close(fd);
	return auth_mode ?
	       (auth_seen_client && auth_seen_server && profile_dropped == drop_count ? 0 : 1) :
	       (pr_seen && forward_tsn_seen && profile_dropped == drop_count ? 0 : 1);
}
