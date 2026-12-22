/*
 * Copyright (C) 2026
 * All rights reserved.
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met: source redistributions retain this notice; binary redistributions
 * reproduce it in documentation/materials; contributor names may not endorse
 * derived products without prior written permission.
 * THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT EXPRESS OR IMPLIED WARRANTIES.
 */

/*
 * Exercise a blocking receive across PR-SCTP partial-delivery abandonment.
 * The AF_CONN output hook delivers the first DATA packet, drops subsequent
 * DATA packets from the sender, and allows FORWARD-TSN through. The receiver
 * consumes the partial record and then blocks waiting for its completion.
 */

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <usrsctp.h>

#define PORT 5017
#define MESSAGE_SIZE 16384
#define RECEIVE_SIZE 4096
#define PARTIAL_POINT 512
#define PR_TTL_MS 500
#define TEST_TIMEOUT_SECONDS 10

struct endpoint {
	struct endpoint *peer;
	struct socket *sock;
};

static struct endpoint a, b;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int filter_data;
static int first_data_delivered;
static int later_data_dropped;
static int forward_tsn_delivered;
static int first_receive_done;
static int second_receive_done;
static int notification_seen;
static int receive_failed;
static int receive_errno;

static int
packet_has_chunk(const void *buf, size_t length, uint8_t type)
{
	const uint8_t *p = buf;
	size_t offset = 12;

	if (length < offset) {
		return (0);
	}
	while (offset + 4 <= length) {
		uint16_t chunk_length;
		if (p[offset] == type) {
			return (1);
		}
		memcpy(&chunk_length, p + offset + 2, sizeof(chunk_length));
		chunk_length = ntohs(chunk_length);
		if (chunk_length < 4 || offset + chunk_length > length) {
			return (0);
		}
		offset += (chunk_length + 3U) & ~3U;
	}
	return (0);
}

static int
output(void *addr, void *buf, size_t length, uint8_t tos, uint8_t set_df)
{
	struct endpoint *from = addr;
	struct endpoint *to = from->peer;
	int drop = 0;

	(void)tos;
	(void)set_df;
	if (from == &a) {
		pthread_mutex_lock(&mutex);
		if (filter_data && packet_has_chunk(buf, length, 0)) {
			if (!first_data_delivered) {
				first_data_delivered = 1;
			} else {
				later_data_dropped++;
				drop = 1;
			}
		}
		if (filter_data && packet_has_chunk(buf, length, 192)) {
			forward_tsn_delivered++;
			pthread_cond_broadcast(&cond);
		}
		pthread_mutex_unlock(&mutex);
	}
	if (!drop) {
		usrsctp_conninput(to, buf, length, 0);
	}
	return (0);
}

static void *
receive_thread(void *unused)
{
	unsigned char buffer[RECEIVE_SIZE];
	struct sockaddr_conn from;
	struct sctp_rcvinfo rcvinfo;
	socklen_t fromlen, infolen;
	unsigned int infotype;
	int flags;
	ssize_t n;
	int calls = 0;

	(void)unused;
	for (;;) {
		memset(&from, 0, sizeof(from));
		memset(&rcvinfo, 0, sizeof(rcvinfo));
		fromlen = sizeof(from);
		infolen = sizeof(rcvinfo);
		infotype = 0;
		flags = 0;
		n = usrsctp_recvv(b.sock, buffer, sizeof(buffer),
		                  (struct sockaddr *)&from, &fromlen,
		                  &rcvinfo, &infolen, &infotype, &flags);
		calls++;
		if (n < 0) {
			pthread_mutex_lock(&mutex);
			receive_failed = 1;
			receive_errno = errno;
			pthread_cond_broadcast(&cond);
			pthread_mutex_unlock(&mutex);
			return (NULL);
		}
		if (calls == 1) {
			if (n == 0 || (flags & MSG_EOR)) {
				pthread_mutex_lock(&mutex);
				receive_failed = 1;
				pthread_cond_broadcast(&cond);
				pthread_mutex_unlock(&mutex);
				return (NULL);
			}
			pthread_mutex_lock(&mutex);
			first_receive_done = 1;
			pthread_cond_broadcast(&cond);
			pthread_mutex_unlock(&mutex);
			continue;
		}
		if ((flags & MSG_NOTIFICATION) && n >= (ssize_t)sizeof(struct sctp_pdapi_event)) {
			const struct sctp_pdapi_event *event = (const struct sctp_pdapi_event *)buffer;
			if (event->pdapi_type == SCTP_PARTIAL_DELIVERY_EVENT &&
			    event->pdapi_indication == SCTP_PARTIAL_DELIVERY_ABORTED) {
				pthread_mutex_lock(&mutex);
				notification_seen = 1;
				second_receive_done = 1;
				pthread_cond_broadcast(&cond);
				pthread_mutex_unlock(&mutex);
				return (NULL);
			}
		}
		if (calls >= 4) {
			pthread_mutex_lock(&mutex);
			receive_failed = 1;
			pthread_cond_broadcast(&cond);
			pthread_mutex_unlock(&mutex);
			return (NULL);
		}
	}
}

static struct socket *
create_socket(struct endpoint *ep)
{
	struct sockaddr_conn addr;
	struct socket *so;

	so = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
	if (so == NULL) {
		perror("usrsctp_socket");
		exit(EXIT_FAILURE);
	}
	usrsctp_set_non_blocking(so, 1);
	memset(&addr, 0, sizeof(addr));
	addr.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
	addr.sconn_len = sizeof(addr);
#endif
	addr.sconn_port = htons(PORT);
	addr.sconn_addr = ep;
	if (usrsctp_bind(so, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		perror("usrsctp_bind");
		exit(EXIT_FAILURE);
	}
	return (so);
}

static int
established(struct socket *so)
{
	struct sctp_status status;
	socklen_t length = sizeof(status);
	return (usrsctp_getsockopt(so, IPPROTO_SCTP, SCTP_STATUS, &status, &length) == 0 &&
	        status.sstat_state == SCTP_ESTABLISHED);
}

static void
wait_for_flag(int *flag, const char *what)
{
	struct timespec deadline;
	int rc = 0;

	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += TEST_TIMEOUT_SECONDS;
	pthread_mutex_lock(&mutex);
	while (!*flag && !receive_failed && rc == 0) {
		rc = pthread_cond_timedwait(&cond, &mutex, &deadline);
	}
	if (!*flag) {
		fprintf(stderr, "Timed out waiting for %s (rc=%d errno=%d)\n",
		        what, rc, receive_errno);
		pthread_mutex_unlock(&mutex);
		exit(EXIT_FAILURE);
	}
	pthread_mutex_unlock(&mutex);
}

int
main(void)
{
	pthread_t receiver;
	struct socket *listener;
	setvbuf(stderr, NULL, _IONBF, 0);
	struct sockaddr_conn peer;
	struct sctp_event event;
	struct sctp_sendv_spa spa;
	unsigned char message[MESSAGE_SIZE];
	struct timespec pause = {0, 10000000};
	int i, rc, elapsed;

	a.peer = &b;
	b.peer = &a;
	fprintf(stderr, "R5_TRACE before_init\n");
	usrsctp_init(0, output, NULL);
	fprintf(stderr, "R5_TRACE after_init\n");
	usrsctp_sysctl_set_sctp_ecn_enable(0);
	fprintf(stderr, "R5_TRACE after_sysctl\n");
	fprintf(stderr, "R5_TRACE after_sysctl\n");
	usrsctp_register_address(&a);
	usrsctp_register_address(&b);
	fprintf(stderr, "R5_TRACE after_register\n");
	a.sock = create_socket(&a);
	fprintf(stderr, "R5_TRACE after_socket_a\n");
	b.sock = create_socket(&b);
	fprintf(stderr, "R5_TRACE after_socket_b\n");
	memset(&peer, 0, sizeof(peer));
	peer.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
	peer.sconn_len = sizeof(peer);
#endif
	peer.sconn_port = htons(PORT);
	peer.sconn_addr = &b;
	if (usrsctp_listen(listener, 1) < 0) {
		perror("usrsctp_listen");
		return (EXIT_FAILURE);
	}
	fprintf(stderr, "R5_TRACE listener_ready\n");
	if (usrsctp_connect(a.sock, (struct sockaddr *)&peer, sizeof(peer)) < 0 &&
	    errno != EINPROGRESS) {
		perror("usrsctp_connect");
		return (EXIT_FAILURE);
	}
	fprintf(stderr, "R5_TRACE client_connect_started\n");
	{
		struct socket *accepted = NULL;
		for (i = 0; i < 10000 && accepted == NULL; i++) {
			accepted = usrsctp_accept(listener, NULL, NULL);
			if (accepted == NULL) {
				nanosleep(&pause, NULL);
			}
		}
		if (accepted == NULL) {
			fprintf(stderr, "R5_TRACE accept_failed errno=%d\n", errno);
			return (EXIT_FAILURE);
		}
		b.sock = accepted;
		fprintf(stderr, "R5_TRACE accepted_child\n");
	}
	for (i = 0; i < 10000 && (!established(a.sock) || !established(b.sock)); i++) {
		nanosleep(&pause, NULL);
	}
	if (!established(a.sock) || !established(b.sock)) {
		fprintf(stderr, "Association did not establish\n");
		return (EXIT_FAILURE);
	}
	{
		uint32_t point = PARTIAL_POINT;
		if (usrsctp_setsockopt(b.sock, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT,
		                       &point, sizeof(point)) < 0) {
			perror("SCTP_PARTIAL_DELIVERY_POINT");
			return (EXIT_FAILURE);
		}
	}
	memset(&event, 0, sizeof(event));
	event.se_assoc_id = SCTP_ALL_ASSOC;
	event.se_type = SCTP_PARTIAL_DELIVERY_EVENT;
	event.se_on = 1;
	if (usrsctp_setsockopt(b.sock, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
		perror("SCTP_EVENT");
		return (EXIT_FAILURE);
	}
	if (usrsctp_set_non_blocking(b.sock, 0) < 0) {
		perror("set blocking receive");
		return (EXIT_FAILURE);
	}
	rc = pthread_create(&receiver, NULL, receive_thread, NULL);
	if (rc != 0) {
		fprintf(stderr, "pthread_create: %s\n", strerror(rc));
		return (EXIT_FAILURE);
	}
	memset(&spa, 0, sizeof(spa));
	spa.sendv_flags = SCTP_SEND_SNDINFO_VALID | SCTP_SEND_PRINFO_VALID;
	spa.sendv_prinfo.pr_policy = SCTP_PR_SCTP_TTL;
	spa.sendv_prinfo.pr_value = PR_TTL_MS;
	memset(message, 0x5a, sizeof(message));
	pthread_mutex_lock(&mutex);
	filter_data = 1;
	pthread_mutex_unlock(&mutex);
	if (usrsctp_sendv(a.sock, message, sizeof(message), NULL, 0, &spa,
	                  sizeof(spa), SCTP_SENDV_SPA, 0) != (ssize_t)sizeof(message)) {
		perror("usrsctp_sendv");
		return (EXIT_FAILURE);
	}
	wait_for_flag(&first_receive_done, "first partial receive");
	fprintf(stderr, "R5_TRACE first_partial_received\\n");
	wait_for_flag(&forward_tsn_delivered, "FORWARD-TSN after TTL expiry");
	fprintf(stderr, "R5_TRACE forward_tsn_output_count=%d dropped_data=%d\\n", forward_tsn_delivered, later_data_dropped);
	wait_for_flag(&second_receive_done, "partial-delivery-aborted notification");
	fprintf(stderr, "R5_TRACE aborted_notification_seen\\n");
	pthread_join(receiver, NULL);
	if (!notification_seen || later_data_dropped == 0) {
		fprintf(stderr, "Expected abandonment not observed: notification=%d dropped=%d\n",
		        notification_seen, later_data_dropped);
		return (EXIT_FAILURE);
	}
	usrsctp_close(a.sock);
	usrsctp_close(b.sock);
	usrsctp_close(listener);
	usrsctp_deregister_address(&a);
	usrsctp_deregister_address(&b);
	for (elapsed = 0; usrsctp_finish() != 0; elapsed += 100) {
		if (elapsed >= 10000) {
			fprintf(stderr, "usrsctp_finish() did not complete\n");
			return (EXIT_FAILURE);
		}
		usleep(100000);
	}
	printf("Passed: blocking receive observed PR-SCTP partial-delivery abandonment\n");
	return (EXIT_SUCCESS);
}
