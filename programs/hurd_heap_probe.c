/*
 * GNU Hurd heap-corruption isolation probe.
 *
 * Run each mode in a fresh process:
 *   init-exit    usrsctp_init(), then exit without teardown
 *   init-finish  usrsctp_init(), allocator probe, then usrsctp_finish()
 *   threads      init, UDP sockets and packet-reader threads, clean shutdown
 *   register     threads stage plus first AF_CONN address registration
 */

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

#include "usrsctp.h"

struct reader {
	int fd;
};

static int
discard_output(void *address, void *buffer, size_t length, uint8_t tos, uint8_t set_df)
{
	(void)address;
	(void)buffer;
	(void)length;
	(void)tos;
	(void)set_df;
	return (0);
}

static void
quiet_debug(const char *format, ...)
{
	(void)format;
}

static void *
read_packets(void *arg)
{
	struct reader *reader = (struct reader *)arg;
	char buffer[2048];

	for (;;) {
		if (recv(reader->fd, buffer, sizeof(buffer), 0) >= 0 || errno != EINTR)
			break;
	}
	return (NULL);
}

static int
make_udp_socket(struct sockaddr_in *address)
{
	int fd;
	socklen_t length = sizeof(*address);

	fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0) {
		perror("socket");
		return (-1);
	}
	memset(address, 0, sizeof(*address));
	address->sin_family = AF_INET;
	address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address->sin_port = 0;
	if (bind(fd, (struct sockaddr *)address, sizeof(*address)) < 0 ||
	    getsockname(fd, (struct sockaddr *)address, &length) < 0) {
		perror("bind/getsockname");
		close(fd);
		return (-1);
	}
	return (fd);
}

static int
stop_reader(struct reader *reader, pthread_t thread,
            const struct sockaddr_in *address)
{
	char byte = 0;

	if (sendto(reader->fd, &byte, sizeof(byte), 0,
	           (const struct sockaddr *)address, sizeof(*address)) < 0) {
		perror("sendto reader wakeup");
		return (-1);
	}
	if (pthread_join(thread, NULL) != 0) {
		fprintf(stderr, "pthread_join failed\n");
		return (-1);
	}
	close(reader->fd);
	return (0);
}

static int
allocator_probe(void)
{
	void *first = malloc(64);
	void *second;

	if (first == NULL) {
		perror("malloc");
		return (-1);
	}
	memset(first, 0xa5, 64);
	free(first);
	second = malloc(128);
	if (second == NULL) {
		perror("malloc");
		return (-1);
	}
	memset(second, 0x5a, 128);
	free(second);
	return (0);
}

int
main(int argc, char **argv)
{
	struct reader readers[2];
	struct sockaddr_in addresses[2];
	pthread_t threads[2];
	static int address_token;
	int i, registered = 0, finish_status;
	const char *mode;

	if (argc != 2) {
		fprintf(stderr, "usage: %s init-exit|init-finish|threads|register\n", argv[0]);
		return (2);
	}
	mode = argv[1];
	if (strcmp(mode, "init-exit") != 0 &&
	    strcmp(mode, "init-finish") != 0 &&
	    strcmp(mode, "threads") != 0 &&
	    strcmp(mode, "register") != 0) {
		fprintf(stderr, "unknown mode: %s\n", mode);
		return (2);
	}

	fprintf(stderr, "stage: usrsctp_init(0)\n");
	usrsctp_init(0, discard_output, quiet_debug);
	if (strcmp(mode, "init-exit") == 0)
		return (0);

	if (allocator_probe() != 0)
		return (1);
	if (strcmp(mode, "init-finish") == 0)
		goto finish;

	if (strcmp(mode, "threads") == 0 || strcmp(mode, "register") == 0) {
		for (i = 0; i < 2; i++) {
			readers[i].fd = make_udp_socket(&addresses[i]);
			if (readers[i].fd < 0)
				return (1);
			if (pthread_create(&threads[i], NULL, read_packets, &readers[i]) != 0) {
				fprintf(stderr, "pthread_create failed\n");
				return (1);
			}
		}
	}
	if (strcmp(mode, "register") == 0) {
		usrsctp_sysctl_set_sctp_ecn_enable(0);
		fprintf(stderr, "stage: first usrsctp_register_address()\n");
		usrsctp_register_address(&address_token);
		registered = 1;
	}

	if (strcmp(mode, "threads") == 0 || strcmp(mode, "register") == 0) {
		for (i = 0; i < 2; i++) {
			if (stop_reader(&readers[i], threads[i], &addresses[i]) != 0)
				return (1);
		}
	}
	if (registered)
		usrsctp_deregister_address(&address_token);

finish:
	fprintf(stderr, "stage: usrsctp_finish()\n");
	finish_status = usrsctp_finish();
	fprintf(stderr, "usrsctp_finish() returned %d\n", finish_status);
	if (allocator_probe() != 0)
		return (1);
	fprintf(stderr, "stage completed: %s\n", mode);
	return (0);
}
