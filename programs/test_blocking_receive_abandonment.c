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
 * Verify the userspace receive sequence when an ordered PR-SCTP message is
 * abandoned during partial delivery. AF_CONN input is queued and processed by
 * a dedicated thread; conn_output never calls usrsctp_conninput recursively.
 */

#include "pthread_helper.h"
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <usrsctp.h>

#define PORT 5017
#define MAX_PACKETS 256
#define MAX_PACKET_SIZE 2048
#define MESSAGE_SIZE 16384
#define PR_TTL_MS 500
#define TEST_TIMEOUT_SECONDS 10

struct packet {
	size_t length;
	uint8_t data[MAX_PACKET_SIZE];
};

struct pdapi_event_prefix {
	uint16_t type;
	uint16_t flags;
	uint32_t length;
	uint32_t indication;
};

struct endpoint {
	struct endpoint *peer;
	struct socket *sock;
	pthread_mutex_t mutex;
	struct packet queue[MAX_PACKETS];
	unsigned int count;
};

static struct endpoint a, b;
static pthread_t input_thread_id;
static atomic_int stop_input;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static int filter_data;
static int allow_message_b;
static int first_data_delivered;
static int later_data_dropped;
static int forward_tsn_delivered;
static int first_receive_done;
static int first_receive_valid;
static int second_receive_done;
static int notification_seen;
static int third_receive_done;
static int third_receive_valid;
static int receive_failed;
static int receive_errno;

static void
trace_output(const char *tag, const char *format, va_list ap)
{
	struct timespec now;
	char message[2048];
	int length;

	sctp_test_clock_gettime(CLOCK_MONOTONIC, &now);
	length = vsnprintf(message, sizeof(message), format, ap);
	if (length < 0) {
		message[0] = '\0';
	} else {
		message[sizeof(message) - 1] = '\0';
	}
	pthread_mutex_lock(&log_mutex);
	/* fprintf is redirected to Switch debug output by the test runtime. */
	fprintf(stderr, "[+%lld.%03ld] [%s] %s\n", (long long)now.tv_sec,
	        now.tv_nsec / 1000000L, tag, message);
	pthread_mutex_unlock(&log_mutex);
}

static void
tracef(const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	trace_output("test", format, ap);
	va_end(ap);
}

static void
debug_printf(const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	trace_output("usrsctp", format, ap);
	va_end(ap);
}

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

static void
trace_packet_chunks(const char *event, const char *endpoint,
                    const void *data, size_t length)
{
	const uint8_t *p = data;
	size_t offset = 12;
	char chunks[96];
	size_t used = 0;

	while ((offset + 4 <= length) && (used < sizeof(chunks) - 8)) {
		uint16_t chunk_length;
		int written;

		memcpy(&chunk_length, p + offset + 2, sizeof(chunk_length));
		chunk_length = ntohs(chunk_length);
		if ((chunk_length < 4) || (offset + chunk_length > length)) {
			break;
		}
		written = snprintf(chunks + used, sizeof(chunks) - used,
		                   "%s%u", used == 0 ? "" : ",",
		                   (unsigned int)p[offset]);
		if (written < 0) {
			break;
		}
		used += (size_t)written;
		offset += (chunk_length + 3U) & ~3U;
	}
	if (used == 0) {
		(void)snprintf(chunks, sizeof(chunks), "none");
	}
	tracef("%s endpoint=%s len=%zu chunks=%s", event, endpoint, length,
	       chunks);
}

static int
conn_output(void *addr, void *buf, size_t length, uint8_t tos, uint8_t set_df)
{
	/* AF_CONN addr is the path handle; peer identifies the receiving endpoint. */
	struct endpoint *from = addr;
	struct endpoint *to = from->peer;
	struct packet *packet;
	int drop = 0;
	int has_forward_tsn = 0;
	int has_data = 0;

	(void)tos;
	(void)set_df;
	if ((to == NULL) || (length > MAX_PACKET_SIZE)) {
		tracef("conn_output invalid destination=%p len=%zu", (void *)to, length);
		return (EINVAL);
	}
	if (from == &a) {
		has_forward_tsn = packet_has_chunk(buf, length, 192);
		has_data = packet_has_chunk(buf, length, 0);
		pthread_mutex_lock(&mutex);
		if (filter_data && has_data && !allow_message_b && !has_forward_tsn) {
			if (!first_data_delivered) {
				first_data_delivered = 1;
			} else {
				later_data_dropped++;
				drop = 1;
			}
		}
		if (filter_data && has_forward_tsn) {
			forward_tsn_delivered = 1;
			pthread_cond_broadcast(&cond);
		}
		pthread_mutex_unlock(&mutex);
		tracef("conn_output A->B len=%zu DATA=%d FORWARD-TSN=%d drop=%d",
		       length, has_data, has_forward_tsn, drop);
	} else {
		tracef("conn_output B->A len=%zu", length);
	}
	trace_packet_chunks("packet-output", to == &a ? "A" : "B", buf, length);
	if (drop) {
		return (0);
	}
	pthread_mutex_lock(&to->mutex);
	if (to->count == MAX_PACKETS) {
		tracef("conn_output queue full destination=%s len=%zu",
		       to == &a ? "A" : "B", length);
		pthread_mutex_unlock(&to->mutex);
		return (ENOBUFS);
	}
	packet = &to->queue[to->count++];
	packet->length = length;
	memcpy(packet->data, buf, length);
	tracef("queued packet destination=%s depth=%u",
	       to == &a ? "A" : "B", to->count);
	pthread_mutex_unlock(&to->mutex);
	return (0);
}
static int
pop_packet(struct endpoint *ep, struct packet *packet)
{
	int found = 0;

	pthread_mutex_lock(&ep->mutex);
	if (ep->count != 0) {
		*packet = ep->queue[0];
		memmove(ep->queue, ep->queue + 1,
		        (ep->count - 1) * sizeof(struct packet));
		ep->count--;
		found = 1;
	}
	pthread_mutex_unlock(&ep->mutex);
	return (found);
}

static int
deliver(struct endpoint *ep)
{
	struct packet packet;
	int count = 0;

	while (pop_packet(ep, &packet)) {
		tracef("conninput endpoint=%s packet=%d len=%zu DATA=%d FORWARD-TSN=%d",
		       ep == &a ? "A" : "B", count + 1, packet.length,
		       packet_has_chunk(packet.data, packet.length, 0),
		       packet_has_chunk(packet.data, packet.length, 192));
		trace_packet_chunks("packet-input", ep == &a ? "A" : "B",
		                    packet.data, packet.length);
		usrsctp_conninput(ep, packet.data, packet.length, 0);
		count++;
	}
	return (count);
}

static int
queues_empty(void)
{
	int empty;

	pthread_mutex_lock(&a.mutex);
	empty = (a.count == 0);
	pthread_mutex_unlock(&a.mutex);
	pthread_mutex_lock(&b.mutex);
	empty = empty && (b.count == 0);
	pthread_mutex_unlock(&b.mutex);
	return (empty);
}

static void *
input_worker(void *unused)
{
	(void)unused;
	while (!atomic_load(&stop_input) || !queues_empty()) {
		if (deliver(&a) + deliver(&b) == 0) {
			sctp_test_sched_yield();
		}
	}
	return (NULL);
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
	if (usrsctp_set_non_blocking(so, 1) < 0) {
		perror("usrsctp_set_non_blocking");
		exit(EXIT_FAILURE);
	}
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

	memset(&status, 0, sizeof(status));
	status.sstat_assoc_id = SCTP_CURRENT_ASSOC;
	return (usrsctp_getsockopt(so, IPPROTO_SCTP, SCTP_STATUS,
	                           &status, &length) == 0 &&
	        status.sstat_state == SCTP_ESTABLISHED);
}

static int
receive_shutdown_complete(struct socket *sock)
{
	uint8_t buffer[sizeof(union sctp_notification)];
	struct sockaddr_conn from;
	struct sctp_rcvinfo rcvinfo;
	socklen_t fromlen = sizeof(from);
	socklen_t infolen = sizeof(rcvinfo);
	unsigned int infotype = 0;
	int flags = 0;
	ssize_t n;

	memset(&from, 0, sizeof(from));
	memset(&rcvinfo, 0, sizeof(rcvinfo));
	n = usrsctp_recvv(sock, buffer, sizeof(buffer),
	                  (struct sockaddr *)&from, &fromlen,
	                  &rcvinfo, &infolen, &infotype, &flags);
	if (n < 0) {
		if (errno == EWOULDBLOCK || errno == EAGAIN) {
			return (0);
		}
		tracef("shutdown receive failed socket=%p errno=%d",
		       (void *)sock, errno);
		return (-1);
	}
	if ((flags & MSG_NOTIFICATION) != 0 &&
	    (size_t)n >= sizeof(struct sctp_assoc_change)) {
		union sctp_notification *notification =
		    (union sctp_notification *)buffer;

		if (notification->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
		    notification->sn_assoc_change.sac_state == SCTP_SHUTDOWN_COMP) {
			tracef("SCTP_SHUTDOWN_COMP received socket=%p", (void *)sock);
			return (1);
		}
	}
	return (0);
}

static int
wait_for_shutdown_complete(void)
{
	int client_complete = 0;
	int server_complete = 0;
	int elapsed;

	for (elapsed = 0; elapsed < TEST_TIMEOUT_SECONDS * 1000; elapsed += 10) {
		int rc;

		if (!client_complete) {
			rc = receive_shutdown_complete(a.sock);
			if (rc < 0) {
				return (-1);
			}
			client_complete = rc;
		}
		if (!server_complete) {
			rc = receive_shutdown_complete(b.sock);
			if (rc < 0) {
				return (-1);
			}
			server_complete = rc;
		}
		if (client_complete && server_complete) {
			tracef("graceful shutdown completed on both endpoints");
			return (0);
		}
		sctp_test_usleep(10000);
	}
	tracef("timed out waiting for shutdown completion client=%d server=%d",
	       client_complete, server_complete);
	return (-1);
}

static void
wait_for_flag(int *flag, const char *what)
{
	struct timespec deadline;
	int rc = 0;

	sctp_test_clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += TEST_TIMEOUT_SECONDS;
	tracef("waiting for %s (timeout=%d seconds)", what, TEST_TIMEOUT_SECONDS);
	pthread_mutex_lock(&mutex);
	while (!*flag && !receive_failed && rc == 0) {
		rc = pthread_cond_timedwait(&cond, &mutex, &deadline);
	}
	if (!*flag) {
		int failed = receive_failed;
		int saved_errno = receive_errno;
		pthread_mutex_unlock(&mutex);
		if (failed) {
			tracef("receive worker failed before %s (errno=%d)", what,
			       saved_errno);
		} else {
			tracef("timed out waiting for %s (pthread_cond_timedwait rc=%d errno=%d)",
			       what, rc, saved_errno);
		}
		exit(EXIT_FAILURE);
	}
	pthread_mutex_unlock(&mutex);
	tracef("wait complete: %s", what);
}

static void *
receive_worker(void *unused)
{
	uint8_t buffer[MESSAGE_SIZE];
	struct sockaddr_conn from;
	struct sctp_rcvinfo rcvinfo;
	socklen_t fromlen, infolen;
	unsigned int infotype;
	ssize_t n;
	int flags;
	size_t i, total;

	(void)unused;
	memset(&from, 0, sizeof(from));
	memset(&rcvinfo, 0, sizeof(rcvinfo));
	fromlen = sizeof(from);
	infolen = sizeof(rcvinfo);
	infotype = 0;
	flags = 0;
	errno = 0;
	tracef("receiver: blocking recv #1 begin; expect truncated partial record");
	n = usrsctp_recvv(b.sock, buffer, sizeof(buffer),
	                  (struct sockaddr *)&from, &fromlen,
	                  &rcvinfo, &infolen, &infotype, &flags);
	tracef("receiver: recv #1 n=%zd errno=%d flags=0x%x fromlen=%u infolen=%u "
	       "infotype=%u sid=%u ssn=%u tsn=%u ppid=%u assoc=%u",
	       n, errno, flags, (unsigned int)fromlen, (unsigned int)infolen,
	       infotype, rcvinfo.rcv_sid, rcvinfo.rcv_ssn, rcvinfo.rcv_tsn,
	       rcvinfo.rcv_ppid, rcvinfo.rcv_assoc_id);
	pthread_mutex_lock(&mutex);
	/* The blocked receive returns A as a truncated record when FORWARD-TSN aborts it. */
	if (n <= 0 || n >= MESSAGE_SIZE ||
	    (flags & MSG_NOTIFICATION) != 0 ||
	    (flags & (MSG_EOR | MSG_TRUNC)) != (MSG_EOR | MSG_TRUNC)) {
		receive_failed = 1;
		receive_errno = errno;
	} else {
		first_receive_valid = 1;
		for (i = 0; i < (size_t)n; i++) {
			if (buffer[i] != 0x5a) {
				tracef("receiver: message A payload mismatch offset=%zu value=0x%02x",
				       i, buffer[i]);
				first_receive_valid = 0;
				break;
			}
		}
	}
	first_receive_done = 1;
	tracef("receiver: first record valid=%d n=%zd flags=0x%x EOR=%d TRUNC=%d NOTIFICATION=%d",
	       first_receive_valid, n, flags, !!(flags & MSG_EOR),
	       !!(flags & MSG_TRUNC), !!(flags & MSG_NOTIFICATION));
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&mutex);
	if (!first_receive_valid) {
		return (NULL);
	}

	memset(&from, 0, sizeof(from));
	memset(&rcvinfo, 0, sizeof(rcvinfo));
	fromlen = sizeof(from);
	infolen = sizeof(rcvinfo);
	infotype = 0;
	flags = 0;
	errno = 0;
	tracef("receiver: blocking recv #2 begin; expect PD-ABORTED notification");
	n = usrsctp_recvv(b.sock, buffer, sizeof(buffer),
	                  (struct sockaddr *)&from, &fromlen,
	                  &rcvinfo, &infolen, &infotype, &flags);
	tracef("receiver: recv #2 n=%zd errno=%d flags=0x%x fromlen=%u infolen=%u infotype=%u notification=%d",
	       n, errno, flags, (unsigned int)fromlen, (unsigned int)infolen,
	       infotype, !!(flags & MSG_NOTIFICATION));
	pthread_mutex_lock(&mutex);
	if (n < (ssize_t)sizeof(struct pdapi_event_prefix) ||
	    (flags & MSG_NOTIFICATION) == 0) {
		receive_failed = 1;
	} else {
		const struct pdapi_event_prefix *event =
		    (const struct pdapi_event_prefix *)buffer;

		tracef("receiver: notification type=%u flags=0x%x length=%u indication=%u expected_type=%u expected_indication=%u",
		       event->type, event->flags, event->length, event->indication,
		       SCTP_PARTIAL_DELIVERY_EVENT, SCTP_PARTIAL_DELIVERY_ABORTED);
		if (event->length == (uint32_t)n &&
		    event->type == SCTP_PARTIAL_DELIVERY_EVENT &&
		    event->indication == SCTP_PARTIAL_DELIVERY_ABORTED) {
			notification_seen = 1;
		}
		if (!notification_seen) {
			receive_failed = 1;
		}
	}
	second_receive_done = 1;
	tracef("receiver: PD-ABORTED validated=%d receive_failed=%d",
	       notification_seen, receive_failed);
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&mutex);
	if (!notification_seen) {
		return (NULL);
	}

	total = 0;
	third_receive_valid = 1;
	do {
		memset(&from, 0, sizeof(from));
		memset(&rcvinfo, 0, sizeof(rcvinfo));
		fromlen = sizeof(from);
		infolen = sizeof(rcvinfo);
		infotype = 0;
		flags = 0;
		errno = 0;
		n = usrsctp_recvv(b.sock, buffer, sizeof(buffer),
		                  (struct sockaddr *)&from, &fromlen,
		                  &rcvinfo, &infolen, &infotype, &flags);
		tracef("receiver: recv #3 n=%zd errno=%d flags=0x%x total_before=%zu infotype=%u",
		       n, errno, flags, total, infotype);
		if (n <= 0 || (flags & MSG_NOTIFICATION) != 0 ||
		    total + (size_t)n > MESSAGE_SIZE) {
			third_receive_valid = 0;
			break;
		}
		for (i = 0; i < (size_t)n; i++) {
			if (buffer[i] != 0xa5) {
				tracef("receiver: B payload mismatch offset=%zu value=0x%02x",
				       total + i, buffer[i]);
				third_receive_valid = 0;
				break;
			}
		}
		if (!third_receive_valid)
			break;
		total += (size_t)n;
	} while ((flags & MSG_EOR) == 0 && total < MESSAGE_SIZE);
	if (total != MESSAGE_SIZE || (flags & MSG_EOR) == 0)
		third_receive_valid = 0;
	tracef("receiver: message B valid=%d total=%zu final_flags=0x%x EOR=%d",
	       third_receive_valid, total, flags, !!(flags & MSG_EOR));
	pthread_mutex_lock(&mutex);
	third_receive_done = 1;
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&mutex);
	return (NULL);
}

int
main(void)
{
	pthread_t receiver;
	struct socket *listener, *accepted = NULL;
	struct sockaddr_conn peer;
	struct sctp_event event;
	struct sctp_sendv_spa spa;
	uint8_t message[MESSAGE_SIZE];
	int i, rc, elapsed;

	// cppcheck-suppress invalidFunctionArg ; MinGW defines _IONBF as 4, a valid CRT mode.
	setvbuf(stderr, NULL, _IONBF, 0);
	tracef("test start: fragment_interleave=0 message_size=%d partial_delivery_point=512 ttl_ms=%d",
	       MESSAGE_SIZE, PR_TTL_MS);
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	pthread_mutex_init(&a.mutex, NULL);
	pthread_mutex_init(&b.mutex, NULL);
	a.peer = &b;
	b.peer = &a;
	tracef("initializing usrsctp and AF_CONN endpoints");
	usrsctp_init(0, conn_output, debug_printf);
	usrsctp_register_address(&a);
	usrsctp_register_address(&b);
	if (pthread_create(&input_thread_id, NULL, input_worker, NULL) != 0) {
		fprintf(stderr, "Unable to start AF_CONN input thread\n");
		return (EXIT_FAILURE);
	}

	a.sock = create_socket(&a);
	listener = create_socket(&b);
	if (usrsctp_listen(listener, 1) < 0) {
		perror("usrsctp_listen");
		return (EXIT_FAILURE);
	}
	memset(&peer, 0, sizeof(peer));
	peer.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
	peer.sconn_len = sizeof(peer);
#endif
	peer.sconn_port = htons(PORT);
	peer.sconn_addr = &a;
	rc = usrsctp_connect(a.sock, (struct sockaddr *)&peer, sizeof(peer));
	if (rc < 0 && errno != EINPROGRESS) {
		perror("usrsctp_connect");
		return (EXIT_FAILURE);
	}
	for (elapsed = 0; elapsed < TEST_TIMEOUT_SECONDS * 1000; elapsed++) {
		errno = 0;
		accepted = usrsctp_accept(listener, NULL, NULL);
		if (accepted != NULL) {
			break;
		}
		if (errno != EWOULDBLOCK && errno != EAGAIN) {
			perror("usrsctp_accept");
			return (EXIT_FAILURE);
		}
		sctp_test_usleep(1000);
	}
	if (accepted == NULL) {
		tracef("association setup failed: accept timed out");
		fprintf(stderr, "Association setup failed: accept timed out\n");
		return (EXIT_FAILURE);
	}
	b.sock = accepted;
	for (i = 0; i < TEST_TIMEOUT_SECONDS * 1000; i++) {
		if (established(a.sock) && established(b.sock)) {
			break;
		}
		sctp_test_usleep(1000);
	}
	if (!established(a.sock) || !established(b.sock)) {
		tracef("association setup failed: status not established");
		fprintf(stderr, "Association setup failed: status not established\n");
		return (EXIT_FAILURE);
	}

	memset(&event, 0, sizeof(event));
	event.se_assoc_id = SCTP_CURRENT_ASSOC;
	event.se_type = SCTP_ASSOC_CHANGE;
	event.se_on = 1;
	if (usrsctp_setsockopt(a.sock, IPPROTO_SCTP, SCTP_EVENT,
	                       &event, sizeof(event)) < 0 ||
	    usrsctp_setsockopt(b.sock, IPPROTO_SCTP, SCTP_EVENT,
	                       &event, sizeof(event)) < 0) {
		perror("enable SCTP association-change notifications");
		return (EXIT_FAILURE);
	}

	{
		uint32_t point = 512;

		if (usrsctp_setsockopt(b.sock, IPPROTO_SCTP,
		                       SCTP_PARTIAL_DELIVERY_POINT,
		                       &point, sizeof(point)) < 0) {
			perror("SCTP_PARTIAL_DELIVERY_POINT");
			return (EXIT_FAILURE);
		}
	}
	memset(&event, 0, sizeof(event));
	event.se_assoc_id = SCTP_CURRENT_ASSOC;
	event.se_type = SCTP_PARTIAL_DELIVERY_EVENT;
	event.se_on = 1;
	if (usrsctp_setsockopt(b.sock, IPPROTO_SCTP, SCTP_EVENT,
	                       &event, sizeof(event)) < 0) {
		perror("SCTP_EVENT");
		return (EXIT_FAILURE);
	}
	{
		int fragment_interleave = 0;

		if (usrsctp_setsockopt(b.sock, IPPROTO_SCTP,
		                       SCTP_FRAGMENT_INTERLEAVE,
		                       &fragment_interleave,
		                       sizeof(fragment_interleave)) < 0) {
			perror("SCTP_FRAGMENT_INTERLEAVE=0");
			return (EXIT_FAILURE);
		}
	}
	tracef("configured SCTP_FRAGMENT_INTERLEAVE=0; setting blocking receive mode");
	if (usrsctp_set_non_blocking(b.sock, 0) < 0) {
		perror("set blocking receive");
		return (EXIT_FAILURE);
	}
	if (pthread_create(&receiver, NULL, receive_worker, NULL) != 0) {
		fprintf(stderr, "Unable to start receive thread\n");
		return (EXIT_FAILURE);
	}

	memset(&spa, 0, sizeof(spa));
	spa.sendv_flags = SCTP_SEND_SNDINFO_VALID | SCTP_SEND_PRINFO_VALID;
	spa.sendv_sndinfo.snd_flags = SCTP_EOR;
	spa.sendv_prinfo.pr_policy = SCTP_PR_SCTP_TTL;
	spa.sendv_prinfo.pr_value = PR_TTL_MS;
	memset(message, 0x5a, sizeof(message));
	pthread_mutex_lock(&mutex);
	filter_data = 1;
	pthread_mutex_unlock(&mutex);
	tracef("sending ordered message A with PR-SCTP TTL=%d ms bytes=%d",
	       PR_TTL_MS, MESSAGE_SIZE);
	errno = 0;
	rc = (int)usrsctp_sendv(a.sock, message, sizeof(message), NULL, 0, &spa,
	                        sizeof(spa), SCTP_SENDV_SPA, 0);
	tracef("send message A returned=%d errno=%d", rc, errno);
	if (rc != MESSAGE_SIZE) {
		perror("send partial message A");
		return (EXIT_FAILURE);
	}
	wait_for_flag(&first_receive_done, "partial fragment of message A");
	wait_for_flag(&forward_tsn_delivered, "FORWARD-TSN output");
	wait_for_flag(&second_receive_done, "partial-delivery-aborted notification");
	tracef("post-abandonment state: first_receive_valid=%d pd_aborted=%d dropped_data=%d forward_tsn=%d",
	       first_receive_valid, notification_seen, later_data_dropped,
	       forward_tsn_delivered);
	if (!first_receive_valid || !notification_seen || later_data_dropped == 0) {
		fprintf(stderr, "R5 precondition failed: partial fragment, PD-ABORTED notification, or data filtering missing\n");
		return (EXIT_FAILURE);
	}

	memset(&spa, 0, sizeof(spa));
	spa.sendv_flags = SCTP_SEND_SNDINFO_VALID;
	spa.sendv_sndinfo.snd_flags = SCTP_EOR;
	memset(message, 0xa5, sizeof(message));
	pthread_mutex_lock(&mutex);
	allow_message_b = 1;
	pthread_mutex_unlock(&mutex);
	tracef("sending intact ordered message B bytes=%d", MESSAGE_SIZE);
	errno = 0;
	rc = (int)usrsctp_sendv(a.sock, message, sizeof(message), NULL, 0, &spa,
	                        sizeof(spa), SCTP_SENDV_SPA, 0);
	tracef("send message B returned=%d errno=%d", rc, errno);
	if (rc != MESSAGE_SIZE) {
		perror("send message B");
		return (EXIT_FAILURE);
	}
	wait_for_flag(&third_receive_done, "intact message B");
	pthread_join(receiver, NULL);
	tracef("post-message-B state: third_receive_valid=%d", third_receive_valid);
	if (!third_receive_valid) {
		fprintf(stderr, "R5 receive sequence failed: message B was not intact\n");
		return (EXIT_FAILURE);
	}

	if (usrsctp_set_non_blocking(b.sock, 1) < 0) {
		perror("set non-blocking mode for shutdown notification");
		return (EXIT_FAILURE);
	}
	tracef("initiating one-sided graceful shutdown with SHUT_WR");
	if (usrsctp_shutdown(a.sock, SHUT_WR) < 0) {
		perror("usrsctp_shutdown");
		return (EXIT_FAILURE);
	}
	if (wait_for_shutdown_complete() < 0) {
		fprintf(stderr, "Graceful SCTP shutdown did not complete on both endpoints\n");
		return (EXIT_FAILURE);
	}

	usrsctp_close(a.sock);
	usrsctp_close(b.sock);
	usrsctp_close(listener);
	usrsctp_deregister_address(&a);
	usrsctp_deregister_address(&b);
	atomic_store(&stop_input, 1);
	pthread_join(input_thread_id, NULL);
	for (elapsed = 0; usrsctp_finish() != 0; elapsed += 100) {
		if (elapsed >= 10000) {
			fprintf(stderr, "usrsctp_finish() did not complete\n");
			return (EXIT_FAILURE);
		}
		sctp_test_usleep(100000);
	}
	tracef("test passed; dropped_data=%d", later_data_dropped);
	printf("Passed: abandoned A, PD-ABORTED notification, and intact B receive sequence\n");
	return (EXIT_SUCCESS);
}
