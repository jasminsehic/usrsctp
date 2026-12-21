/*
 * Copyright (C) 2026 Apple Inc.
 *
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the project nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE PROJECT AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE PROJECT OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * Checks that a receive callback can re-enter the socket API.
 *
 * Partial delivery invokes the callback from packet input while SCTP's
 * receive-queue locks are involved. The callback queries socket status and
 * readiness; a lock-order regression must not deadlock, and every delivered
 * byte must arrive exactly once.
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <usrsctp.h>

#define PORT 5001
#define MESSAGE_SIZE 8192
#define PARTIAL_DELIVERY_POINT 1024
#define MAX_PACKETS 256
#define MAX_PACKET_SIZE 2048
#define FINISH_TIMEOUT_MS 10000

struct packet {
	size_t length;
	uint8_t data[MAX_PACKET_SIZE];
};

struct endpoint {
	struct socket *sock;
	struct endpoint *peer;
	struct packet packets[MAX_PACKETS];
	unsigned int count;
};

static struct endpoint endpoint_a, endpoint_b;
static size_t received;
static unsigned int callbacks;
static unsigned int assoc_notifications;
static unsigned int assoc_down_callbacks;
static int callback_error;
static int callback_api;
static int socket_closed_in_callback;
static pthread_t sendall_caller_thread;
static int callback_on_sendall_caller;
static sctp_assoc_t sendall_assoc_id;

#define CALLBACK_GETSOCKOPT 1
#define CALLBACK_GET_EVENTS 2
#define CALLBACK_ASSOC_DOWN 3
#define CALLBACK_SENDALL_ABORT 4

static int
conn_output(void *addr, void *buffer, size_t length, uint8_t tos, uint8_t set_df)
{
	struct endpoint *to = ((struct endpoint *)addr)->peer;

	(void)tos;
	(void)set_df;
	if ((to->count == MAX_PACKETS) || (length > MAX_PACKET_SIZE)) {
		return (0);
	}
	memcpy(to->packets[to->count].data, buffer, length);
	to->packets[to->count].length = length;
	to->count++;
	return (0);
}

static int
deliver(struct endpoint *ep)
{
	struct packet packet;
	unsigned int n = 0;

	while (ep->count != 0) {
		packet = ep->packets[0];
		memmove(ep->packets, ep->packets + 1,
		        (ep->count - 1) * sizeof(struct packet));
		ep->count--;
		usrsctp_conninput(ep, packet.data, packet.length, 0);
		n++;
	}
	return ((int)n);
}

static uint8_t
pattern(size_t offset)
{
	return ((uint8_t)(offset * 37 + offset / 251));
}

static int
receive_callback(struct socket *sock, union sctp_sockstore addr, void *data,
                 size_t length, struct sctp_rcvinfo rcv, int flags, void *ulp_info)
{
	struct sctp_status status;
	socklen_t status_length = sizeof(status);
	int events;

	(void)addr;
	(void)rcv;
	(void)ulp_info;
	if (flags & MSG_NOTIFICATION) {
		if ((callback_api == CALLBACK_ASSOC_DOWN) ||
		    (callback_api == CALLBACK_SENDALL_ABORT)) {
			struct sctp_assoc_change *sac = data;
			if (callback_api == CALLBACK_SENDALL_ABORT) {
				callback_on_sendall_caller = pthread_equal(pthread_self(), sendall_caller_thread);
			}
			uint16_t expected_state = (callback_api == CALLBACK_SENDALL_ABORT) ?
			    SCTP_COMM_LOST : SCTP_SHUTDOWN_COMP;

			if ((length < sizeof(*sac)) ||
			    (sac->sac_type != SCTP_ASSOC_CHANGE) ||
			    (sac->sac_state != expected_state)) {
				callback_error = 1;
			}
			assoc_notifications++;
		}
		free(data);
		return (1);
	}
	if ((callback_api == CALLBACK_ASSOC_DOWN) &&
	    (data == NULL) && (length == 0)) {
		if ((assoc_notifications != 1) || (assoc_down_callbacks != 0)) {
			callback_error = 1;
		}
		assoc_down_callbacks++;
		/*
		 * Close from the terminal callback. The callback queue's socket,
		 * endpoint and association references must keep teardown safe.
		 */
		usrsctp_close(sock);
		socket_closed_in_callback = 1;
		return (1);
	}

	/*
	 * These calls deliberately re-enter the public API on the same socket
	 * from inside the receive callback.
	 */
	if (callback_api == CALLBACK_GETSOCKOPT) {
		if ((usrsctp_getsockopt(sock, IPPROTO_SCTP, SCTP_STATUS,
		                        &status, &status_length) < 0) ||
		    (status.sstat_state != SCTP_ESTABLISHED)) {
			callback_error = 1;
		}
	} else if (callback_api == CALLBACK_GET_EVENTS) {
		events = usrsctp_get_events(sock);
		if (events < 0) {
			callback_error = 1;
		}
	}
	if (received + length > MESSAGE_SIZE) {
		callback_error = 1;
	} else {
		size_t i;
		const uint8_t *bytes = data;

		for (i = 0; i < length; i++) {
			if (bytes[i] != pattern(received + i)) {
				callback_error = 1;
				break;
			}
		}
		received += length;
	}
	callbacks++;
	free(data);
	return (1);
}

static struct socket *
open_socket(struct endpoint *ep, int with_callback)
{
	struct socket *sock;
	struct sockaddr_conn address, remote_address;
	struct linger linger;

	sock = usrsctp_socket(AF_CONN,
	                      (callback_api == CALLBACK_SENDALL_ABORT) ? SOCK_SEQPACKET : SOCK_STREAM,
	                      IPPROTO_SCTP,
	                      with_callback ? receive_callback : NULL,
	                      NULL, 0, NULL);
	if (sock == NULL) {
		perror("usrsctp_socket");
		exit(EXIT_FAILURE);
	}
	/* The peer socket is created after this one, so connect must not block. */
	usrsctp_set_non_blocking(sock, 1);
	linger.l_onoff = 1;
	linger.l_linger = 0;
	if (usrsctp_setsockopt(sock, SOL_SOCKET, SO_LINGER, &linger, sizeof(linger)) < 0) {
		perror("SO_LINGER");
		exit(EXIT_FAILURE);
	}
	memset(&address, 0, sizeof(address));
	address.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
	address.sconn_len = sizeof(address);
#endif
	address.sconn_port = htons(PORT);
	address.sconn_addr = ep;
	if (usrsctp_bind(sock, (struct sockaddr *)&address, sizeof(address)) < 0) {
		perror("usrsctp_bind");
		exit(EXIT_FAILURE);
	}
	if (callback_api == CALLBACK_SENDALL_ABORT) {
		if (ep == &endpoint_b) {
			if (usrsctp_listen(sock, 1) < 0) {
				perror("usrsctp_listen");
				exit(EXIT_FAILURE);
			}
		} else {
			remote_address = address;
			remote_address.sconn_addr = ep->peer;
			if (usrsctp_connect(sock, (struct sockaddr *)&remote_address,
			                    sizeof(remote_address)) < 0 && errno != EINPROGRESS) {
				perror("usrsctp_connect");
				exit(EXIT_FAILURE);
			}
		}
	} else if (usrsctp_connect(sock, (struct sockaddr *)&address, sizeof(address)) < 0 &&
	           errno != EINPROGRESS) {
		perror("usrsctp_connect");
		exit(EXIT_FAILURE);
	}
	return (sock);
}

static int
established(struct socket *sock)
{
	struct sctp_status status;
	socklen_t length = sizeof(status);

	return ((usrsctp_getsockopt(sock, IPPROTO_SCTP, SCTP_STATUS,
	                            &status, &length) == 0) &&
	        (status.sstat_state == SCTP_ESTABLISHED));
}

static int
run_sendall_abort_test(void)
{
	struct socket *client, *server;
	struct sockaddr_in server_address;
	struct sctp_event event;
	struct sctp_sndinfo sndinfo;
	struct sctp_status status;
	uint8_t message = 'A';
	sctp_assoc_t assoc_id = 0;
	socklen_t status_length;
	unsigned int i;
	int ms;

	memset(&server_address, 0, sizeof(server_address));
	server_address.sin_family = AF_INET;
	server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	server_address.sin_port = htons(PORT);

	usrsctp_init(9899, NULL, NULL);
	usrsctp_sysctl_set_sctp_ecn_enable(0);

	server = usrsctp_socket(AF_INET, SOCK_SEQPACKET, IPPROTO_SCTP,
	                        NULL, NULL, 0, NULL);
	if (server == NULL) {
		perror("usrsctp_socket server");
		return (EXIT_FAILURE);
	}
	if (usrsctp_bind(server, (struct sockaddr *)&server_address,
	                 sizeof(server_address)) < 0 ||
	    usrsctp_listen(server, 1) < 0) {
		perror("server bind/listen");
		return (EXIT_FAILURE);
	}

	client = usrsctp_socket(AF_INET, SOCK_SEQPACKET, IPPROTO_SCTP,
	                        receive_callback, NULL, 0, NULL);
	if (client == NULL) {
		perror("usrsctp_socket client");
		return (EXIT_FAILURE);
	}
	usrsctp_set_non_blocking(client, 1);
	if (usrsctp_connect(client, (struct sockaddr *)&server_address,
	                    sizeof(server_address)) < 0 && errno != EINPROGRESS) {
		perror("usrsctp_connect");
		return (EXIT_FAILURE);
	}

	for (i = 0; i < 10000; i++) {
		assoc_id = usrsctp_getassocid(client, (struct sockaddr *)&server_address);
		if (assoc_id != 0) {
			memset(&status, 0, sizeof(status));
			status.sstat_assoc_id = assoc_id;
			status_length = sizeof(status);
			if ((usrsctp_getsockopt(client, IPPROTO_SCTP, SCTP_STATUS,
			                        &status, &status_length) == 0) &&
			    (status.sstat_state == SCTP_ESTABLISHED)) {
				break;
			}
		}
		usleep(1000);
	}
	if (i == 10000) {
		fprintf(stderr, "One-to-many association was not established\n");
		return (EXIT_FAILURE);
	}

	memset(&event, 0, sizeof(event));
	event.se_assoc_id = assoc_id;
	event.se_type = SCTP_ASSOC_CHANGE;
	event.se_on = 1;
	if (usrsctp_setsockopt(client, IPPROTO_SCTP, SCTP_EVENT,
	                       &event, sizeof(event)) < 0) {
		perror("SCTP_EVENT");
		return (EXIT_FAILURE);
	}

	memset(&sndinfo, 0, sizeof(sndinfo));
	sndinfo.snd_flags = SCTP_ABORT | SCTP_SENDALL;
	sendall_caller_thread = pthread_self();
	if (usrsctp_sendv(client, &message, sizeof(message), NULL, 0,
	                  &sndinfo, sizeof(sndinfo), SCTP_SENDV_SNDINFO, 0) < 0) {
		perror("usrsctp_sendv SCTP_SENDALL|SCTP_ABORT");
		return (EXIT_FAILURE);
	}

	for (i = 0; (i < 10000) && (assoc_notifications == 0); i++) {
		usleep(1000);
	}
	if (callback_error || (assoc_notifications != 1) || callback_on_sendall_caller) {
		fprintf(stderr,
		        "Iterator-thread send-all abort callback failed: notifications=%u caller_thread=%d error=%d\n",
		        assoc_notifications, callback_on_sendall_caller, callback_error);
		return (EXIT_FAILURE);
	}
	printf("Iterator-thread send-all abort notification delivered on the iterator thread\n");

	usrsctp_close(client);
	usrsctp_close(server);
	for (ms = 0; usrsctp_finish() != 0; ms += 100) {
		if (ms >= FINISH_TIMEOUT_MS) {
			fprintf(stderr, "usrsctp_finish() did not complete\n");
			return (EXIT_FAILURE);
		}
		usleep(100000);
	}
	return (EXIT_SUCCESS);
}

int
main(int argc, char **argv)
{
	uint8_t message[MESSAGE_SIZE];
	struct sctp_sndinfo sndinfo;
	uint32_t point = PARTIAL_DELIVERY_POINT;
	unsigned int i;
	int ms;

	if ((argc != 2) ||
	    ((strcmp(argv[1], "getsockopt") != 0) &&
	     (strcmp(argv[1], "get_events") != 0) &&
	     (strcmp(argv[1], "assoc_down") != 0) &&
	     (strcmp(argv[1], "sendall_abort") != 0))) {
		fprintf(stderr, "Usage: %s getsockopt|get_events|assoc_down\n", argv[0]);
		return (EXIT_FAILURE);
	}
	if (strcmp(argv[1], "sendall_abort") == 0) {
		callback_api = CALLBACK_SENDALL_ABORT;
	} else if (strcmp(argv[1], "assoc_down") == 0) {
		callback_api = CALLBACK_ASSOC_DOWN;
	} else {
		callback_api = (strcmp(argv[1], "getsockopt") == 0) ?
		    CALLBACK_GETSOCKOPT : CALLBACK_GET_EVENTS;
	}
	printf("Testing receive callback re-entry: %s\n", argv[1]);
	fflush(stdout);

	endpoint_a.peer = &endpoint_b;
	endpoint_b.peer = &endpoint_a;
	usrsctp_init(0, conn_output, NULL);
	usrsctp_sysctl_set_sctp_ecn_enable(0);
	usrsctp_register_address(&endpoint_a);
	usrsctp_register_address(&endpoint_b);
	endpoint_a.sock = open_socket(&endpoint_a, callback_api == CALLBACK_SENDALL_ABORT);
	endpoint_b.sock = open_socket(&endpoint_b, callback_api != CALLBACK_SENDALL_ABORT);
	if (usrsctp_setsockopt(endpoint_b.sock, IPPROTO_SCTP,
	                       SCTP_PARTIAL_DELIVERY_POINT,
	                       &point, sizeof(point)) < 0) {
		perror("SCTP_PARTIAL_DELIVERY_POINT");
		return (EXIT_FAILURE);
	}
	for (i = 0; i < 10000; i++) {
		deliver(&endpoint_a);
		deliver(&endpoint_b);
		if (callback_api == CALLBACK_SENDALL_ABORT) {
			struct sockaddr_conn remote_address;
			struct sctp_status status;
			socklen_t status_length = sizeof(status);

			memset(&remote_address, 0, sizeof(remote_address));
			remote_address.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
			remote_address.sconn_len = sizeof(remote_address);
#endif
			remote_address.sconn_port = htons(PORT);
			remote_address.sconn_addr = &endpoint_b;
			sendall_assoc_id = usrsctp_getassocid(endpoint_a.sock,
			                                      (struct sockaddr *)&remote_address);
			if (sendall_assoc_id != 0) {
				memset(&status, 0, sizeof(status));
				status.sstat_assoc_id = sendall_assoc_id;
				if ((usrsctp_getsockopt(endpoint_a.sock, IPPROTO_SCTP,
				                        SCTP_STATUS, &status, &status_length) == 0) &&
				    (status.sstat_state == SCTP_ESTABLISHED)) {
					break;
				}
			}
		} else if (established(endpoint_a.sock) && established(endpoint_b.sock)) {
			break;
		}
		usleep(1000);
	}
	if (i == 10000) {
		fprintf(stderr, "Association was not established\n");
		return (EXIT_FAILURE);
	}
	if ((callback_api == CALLBACK_ASSOC_DOWN) ||
	    (callback_api == CALLBACK_SENDALL_ABORT)) {
		struct sctp_event event;

		memset(&event, 0, sizeof(event));
		event.se_assoc_id = (callback_api == CALLBACK_SENDALL_ABORT) ?
		    sendall_assoc_id : SCTP_CURRENT_ASSOC;
		event.se_type = SCTP_ASSOC_CHANGE;
		event.se_on = 1;
		if (usrsctp_setsockopt((callback_api == CALLBACK_SENDALL_ABORT) ? endpoint_a.sock : endpoint_b.sock,
		                       IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
			perror("SCTP_EVENT");
			return (EXIT_FAILURE);
		}
	}
	for (i = 0; i < MESSAGE_SIZE; i++) {
		message[i] = pattern(i);
	}
	memset(&sndinfo, 0, sizeof(sndinfo));
	if (callback_api == CALLBACK_SENDALL_ABORT) {
		sendall_caller_thread = pthread_self();
		sndinfo.snd_flags = SCTP_ABORT | SCTP_SENDALL;
		if (usrsctp_sendv(endpoint_a.sock, message, 1, NULL, 0,
		                  &sndinfo, sizeof(sndinfo), SCTP_SENDV_SNDINFO, 0) < 0) {
			perror("usrsctp_sendv SCTP_SENDALL|SCTP_ABORT");
			return (EXIT_FAILURE);
		}
	} else if (usrsctp_sendv(endpoint_a.sock, message, sizeof(message), NULL, 0,
	                         &sndinfo, sizeof(sndinfo), SCTP_SENDV_SNDINFO, 0) != MESSAGE_SIZE) {
		perror("usrsctp_sendv");
		return (EXIT_FAILURE);
	}
	if (callback_api != CALLBACK_SENDALL_ABORT) {
		for (i = 0; (i < 10000) && (received < MESSAGE_SIZE); i++) {
			deliver(&endpoint_a);
			deliver(&endpoint_b);
		}
	}
	if (callback_api == CALLBACK_ASSOC_DOWN) {
		if (usrsctp_shutdown(endpoint_a.sock, SHUT_WR) < 0) {
			perror("usrsctp_shutdown");
			return (EXIT_FAILURE);
		}
		for (i = 0; (i < 10000) && (assoc_down_callbacks == 0); i++) {
			deliver(&endpoint_a);
			deliver(&endpoint_b);
			usleep(1000);
		}
		if (callback_error || (assoc_notifications != 1) ||
		    (assoc_down_callbacks != 1) || !socket_closed_in_callback) {
			fprintf(stderr,
			        "Association-down callback failed: notifications=%u terminal=%u closed=%d error=%d\n",
			        assoc_notifications, assoc_down_callbacks,
			        socket_closed_in_callback, callback_error);
			return (EXIT_FAILURE);
		}
		printf("Association-down notification and terminal callback delivered in order; socket closed from callback\n");
	} else if (callback_api == CALLBACK_SENDALL_ABORT) {
		for (i = 0; (i < 10000) && (assoc_notifications == 0); i++) {
			usleep(1000);
		}
		if (callback_error || (assoc_notifications != 1) || callback_on_sendall_caller) {
			fprintf(stderr,
			        "Iterator-thread send-all abort notification failed: notifications=%u caller_thread=%d error=%d\\n",
			        assoc_notifications, callback_on_sendall_caller, callback_error);
			return (EXIT_FAILURE);
		}
		printf("Iterator-thread send-all abort notification delivered\\n");
	} else {
		if (callback_error || (received != MESSAGE_SIZE) || (callbacks < 2)) {
			fprintf(stderr,
			        "Callback re-entry failed: bytes=%zu callbacks=%u error=%d\n",
			        received, callbacks, callback_error);
			return (EXIT_FAILURE);
		}
		printf("Receive callback re-entered socket API successfully (%u callbacks, %zu bytes)\n",
		       callbacks, received);
	}

	if ((callback_api != CALLBACK_SENDALL_ABORT) || !socket_closed_in_callback) {
		usrsctp_close(endpoint_a.sock);
	}
	if ((callback_api == CALLBACK_SENDALL_ABORT) || !socket_closed_in_callback) {
		usrsctp_close(endpoint_b.sock);
	}
	usrsctp_deregister_address(&endpoint_a);
	usrsctp_deregister_address(&endpoint_b);
	for (ms = 0; usrsctp_finish() != 0; ms += 100) {
		if (ms >= FINISH_TIMEOUT_MS) {
			fprintf(stderr, "usrsctp_finish() did not complete\n");
			return (EXIT_FAILURE);
		}
		usleep(100000);
	}
	return (EXIT_SUCCESS);
}
