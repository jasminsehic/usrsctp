/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Regression test for stale SCTP AUTH state during late ASCONF association
 * lookup. The listener is bound to all AF_CONN addresses. An ASCONF packet
 * delivered on a different registered address therefore misses the normal
 * source-address lookup but can find the association by verification tag
 * using the zero IPv4 lookup address.
 *
 * A valid AUTH-protected DATA packet is delivered first. The subsequent
 * unauthenticated ASCONF must still be rejected.
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <usrsctp.h>

#define SERVER_PORT 5000
#define CLIENT_PORT 5001
#define QUEUE_SIZE 128
#define PACKET_SIZE 2048
#define AUTH_KEY "usrsctp-asconf-auth-test"

#define TEST_SCTP_AUTH 0x0f
#define TEST_SCTP_INIT_ACK 0x02
#define TEST_SCTP_DATA 0x00
#define TEST_SCTP_ASCONF 0xc1
#define TEST_SCTP_ASCONF_ACK 0x80
#define TEST_SCTP_IPV4_ADDRESS 0x0005
#define TEST_SCTP_NAT_VTAGS 0xc008

struct packet {
	int to;
	size_t length;
	uint8_t data[PACKET_SIZE];
};

static struct packet queue[QUEUE_SIZE];
static unsigned int qhead;
static unsigned int qtail;
static uint32_t server_vtag;
static unsigned int auth_data_packets;
static unsigned int asconf_acks;
static unsigned int server_data_received;

static void
fail(const char *what)
{
	fprintf(stderr, "FAIL: %s\n", what);
	exit(EXIT_FAILURE);
}

static int
packet_has_chunk(const uint8_t *data, size_t length, uint8_t wanted)
{
	size_t offset = 12;

	while (offset + 4 <= length) {
		size_t chunk_length = ((size_t)data[offset + 2] << 8) |
		                      data[offset + 3];

		if (chunk_length < 4 || offset + chunk_length > length)
			return (0);
		if (data[offset] == wanted)
			return (1);
		offset += (chunk_length + 3) & ~(size_t)3;
	}
	return (0);
}

static int
conn_output(void *addr, void *buffer, size_t length, uint8_t tos, uint8_t set_df)
{
	intptr_t address = (intptr_t)addr;
	int from;
	struct packet *packet;
	const uint8_t *data = (const uint8_t *)buffer;

	(void)tos;
	(void)set_df;
	if (length < 12 || length > PACKET_SIZE)
		fail("invalid outgoing packet length");

	if (packet_has_chunk(data, length, TEST_SCTP_ASCONF_ACK))
		asconf_acks++;

	if (address == 2) {
		from = 1;
		if (length >= 20 && data[12] == TEST_SCTP_INIT_ACK) {
			uint32_t tag;
			memcpy(&tag, data + 16, sizeof(tag));
			server_vtag = ntohl(tag);
		}
	} else if (address == 1) {
		from = 0;
		if (packet_has_chunk(data, length, TEST_SCTP_AUTH) &&
		    packet_has_chunk(data, length, TEST_SCTP_DATA))
			auth_data_packets++;
	} else {
		/* The alternate address is used only for the injected packet. */
		return (0);
	}

	if (qtail - qhead >= QUEUE_SIZE)
		fail("packet queue full");
	packet = &queue[qtail++ % QUEUE_SIZE];
	packet->to = 1 - from;
	packet->length = length;
	memcpy(packet->data, buffer, length);
	return (0);
}

static void
deliver_queued(void)
{
	while (qhead < qtail) {
		struct packet packet = queue[qhead++ % QUEUE_SIZE];
		void *address = (void *)(intptr_t)(packet.to + 1);

		usrsctp_conninput(address, packet.data, packet.length, 0);
	}
}

static void
run_for(unsigned int milliseconds)
{
	unsigned int elapsed;

	for (elapsed = 0; elapsed <= milliseconds; elapsed += 10) {
		deliver_queued();
		usrsctp_handle_timers(10);
	}
	deliver_queued();
}

static int
receive_cb(struct socket *sock, union sctp_sockstore addr, void *data,
           size_t length, struct sctp_rcvinfo rcv, int flags, void *ulp_info)
{
	int endpoint = (int)(intptr_t)ulp_info;

	(void)sock;
	(void)addr;
	(void)rcv;
	if (data == NULL)
		return (1);
	if ((flags & MSG_NOTIFICATION) == 0 && endpoint == 1)
		server_data_received++;
	free(data);
	return (1);
}

static void
configure_abortive_close(struct socket *sock)
{
	struct linger linger;

	linger.l_onoff = 1;
	linger.l_linger = 0;
	if (usrsctp_setsockopt(sock, SOL_SOCKET, SO_LINGER,
	                       &linger, sizeof(linger)) < 0)
		fail("setting SO_LINGER");
}

static void
configure_auth(struct socket *sock)
{
	static const uint8_t secret[] = AUTH_KEY;
	uint8_t key_storage[sizeof(struct sctp_authkey) + sizeof(secret)];
	struct sctp_authkey *key = (struct sctp_authkey *)key_storage;
	struct sctp_authkeyid key_id;
	struct sctp_authchunk auth_chunk;

	memset(key_storage, 0, sizeof(key_storage));
	key->sca_assoc_id = SCTP_FUTURE_ASSOC;
	key->sca_keynumber = 1;
	key->sca_keylength = sizeof(secret);
	memcpy(key->sca_key, secret, sizeof(secret));
	if (usrsctp_setsockopt(sock, IPPROTO_SCTP, SCTP_AUTH_KEY,
	                       key, sizeof(key_storage)) < 0)
		fail("setting SCTP_AUTH_KEY");

	memset(&key_id, 0, sizeof(key_id));
	key_id.scact_assoc_id = SCTP_FUTURE_ASSOC;
	key_id.scact_keynumber = 1;
	if (usrsctp_setsockopt(sock, IPPROTO_SCTP, SCTP_AUTH_ACTIVE_KEY,
	                       &key_id, sizeof(key_id)) < 0)
		fail("setting SCTP_AUTH_ACTIVE_KEY");

	auth_chunk.sauth_chunk = TEST_SCTP_DATA;
	if (usrsctp_setsockopt(sock, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
	                       &auth_chunk, sizeof(auth_chunk)) < 0)
		fail("requiring AUTH for DATA");
}

static struct socket *
open_listener(void)
{
	struct socket *sock;
	struct sockaddr_conn address;

	sock = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP,
	                      receive_cb, NULL, 0, (void *)(intptr_t)1);
	if (sock == NULL)
		fail("creating listener");
	usrsctp_set_non_blocking(sock, 1);
	configure_abortive_close(sock);
	configure_auth(sock);

	memset(&address, 0, sizeof(address));
	address.sconn_family = AF_CONN;
	address.sconn_port = htons(SERVER_PORT);
	address.sconn_addr = NULL;
	if (usrsctp_bind(sock, (struct sockaddr *)&address, sizeof(address)) < 0)
		fail("binding wildcard AF_CONN listener");
	if (usrsctp_listen(sock, 1) < 0)
		fail("listening");
	return (sock);
}

static struct socket *
open_client(void)
{
	struct socket *sock;
	struct sockaddr_conn local;
	struct sockaddr_conn remote;

	sock = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP,
	                      receive_cb, NULL, 0, (void *)(intptr_t)0);
	if (sock == NULL)
		fail("creating client");
	usrsctp_set_non_blocking(sock, 1);
	configure_abortive_close(sock);
	configure_auth(sock);

	memset(&local, 0, sizeof(local));
	local.sconn_family = AF_CONN;
	local.sconn_port = htons(CLIENT_PORT);
	local.sconn_addr = (void *)(intptr_t)1;
	if (usrsctp_bind(sock, (struct sockaddr *)&local, sizeof(local)) < 0)
		fail("binding client");

	memset(&remote, 0, sizeof(remote));
	remote.sconn_family = AF_CONN;
	remote.sconn_port = htons(SERVER_PORT);
	remote.sconn_addr = (void *)(intptr_t)1;
	if (usrsctp_connect(sock, (struct sockaddr *)&remote, sizeof(remote)) < 0 &&
	    errno != EINPROGRESS)
		fail("connecting client");
	return (sock);
}

static int
is_established(struct socket *sock)
{
	struct sctp_status status;
	socklen_t length = sizeof(status);

	memset(&status, 0, sizeof(status));
	return (usrsctp_getsockopt(sock, IPPROTO_SCTP, SCTP_STATUS,
	                           &status, &length) == 0 &&
	        status.sstat_state == SCTP_ESTABLISHED);
}

static void
send_data(struct socket *sock)
{
	static const uint8_t payload[] = {0x41, 0x55, 0x54, 0x48};
	struct sctp_sndinfo info;

	memset(&info, 0, sizeof(info));
	info.snd_ppid = htonl(53);
	if (usrsctp_sendv(sock, payload, sizeof(payload), NULL, 0,
	                  &info, sizeof(info), SCTP_SENDV_SNDINFO, 0) !=
	    (ssize_t)sizeof(payload))
		fail("sending AUTH-protected DATA");
}

static size_t
make_unauthenticated_asconf(uint8_t *packet)
{
	uint16_t value16;
	uint32_t value32;
	size_t length = 36;

	memset(packet, 0, length);

	value16 = htons(CLIENT_PORT);
	memcpy(packet, &value16, sizeof(value16));
	value16 = htons(SERVER_PORT);
	memcpy(packet + 2, &value16, sizeof(value16));
	value32 = htonl(server_vtag);
	memcpy(packet + 4, &value32, sizeof(value32));

	packet[12] = TEST_SCTP_ASCONF;
	value16 = htons(24);
	memcpy(packet + 14, &value16, sizeof(value16));
	value32 = htonl(1);
	memcpy(packet + 16, &value32, sizeof(value32));

	/* A zero IPv4 lookup address selects the verification-tag lookup. */
	value16 = htons(TEST_SCTP_IPV4_ADDRESS);
	memcpy(packet + 20, &value16, sizeof(value16));
	value16 = htons(8);
	memcpy(packet + 22, &value16, sizeof(value16));

	/* A harmless NAT-VTAG parameter makes this a valid ASCONF request. */
	value16 = htons(TEST_SCTP_NAT_VTAGS);
	memcpy(packet + 28, &value16, sizeof(value16));
	value16 = htons(8);
	memcpy(packet + 30, &value16, sizeof(value16));
	value32 = htonl(1);
	memcpy(packet + 32, &value32, sizeof(value32));

	value32 = usrsctp_crc32c(packet, length);
	memcpy(packet + 8, &value32, sizeof(value32));
	return (length);
}

int
main(void)
{
	struct socket *listener;
	struct socket *client;
	struct socket *server = NULL;
	struct sctpstat before, after;
	uint8_t packet[PACKET_SIZE];
	size_t packet_length;
	unsigned int elapsed;

	usrsctp_init_nothreads(0, conn_output, NULL);
	usrsctp_sysctl_set_sctp_ecn_enable(0);
	usrsctp_register_address((void *)(intptr_t)1);
	usrsctp_register_address((void *)(intptr_t)2);
	usrsctp_register_address((void *)(intptr_t)3);

	fprintf(stderr, "stage: opening sockets\n");
	listener = open_listener();
	client = open_client();

	fprintf(stderr, "stage: waiting for accept\n");
	for (elapsed = 0; elapsed < 5000 && server == NULL; elapsed += 10) {
		run_for(10);
		server = usrsctp_accept(listener, NULL, NULL);
	}
	if (server == NULL)
		fail("accepting association");
	usrsctp_set_non_blocking(server, 1);
	configure_abortive_close(server);

	fprintf(stderr, "stage: waiting for established\n");
	for (elapsed = 0; elapsed < 5000; elapsed += 10) {
		run_for(10);
		if (is_established(client) && is_established(server))
			break;
	}
	if (!is_established(client) || !is_established(server))
		fail("association did not become established");
	if (server_vtag == 0)
		fail("did not capture server verification tag");

	fprintf(stderr, "stage: sending authenticated DATA\n");
	send_data(client);
	run_for(500);
	if (auth_data_packets == 0 || server_data_received == 0)
		fail("did not deliver an AUTH-protected DATA packet");

	fprintf(stderr, "stage: crafting and injecting ASCONF\n");
	usrsctp_get_stat(&before);
	packet_length = make_unauthenticated_asconf(packet);
	usrsctp_conninput((void *)(intptr_t)3, packet, packet_length, 0);
	run_for(100);
	usrsctp_get_stat(&after);

	fprintf(stderr, "stage: ASCONF processed, authmissing %u -> %u\n", before.sctps_recvauthmissing, after.sctps_recvauthmissing);
	if (after.sctps_recvauthmissing != before.sctps_recvauthmissing + 1)
		fail("ASCONF did not reach the late-lookup AUTH rejection path");
	if (asconf_acks != 0)
		fail("unauthenticated ASCONF was acknowledged");

	fprintf(stderr, "stage: closing sockets\n");
	usrsctp_close(client);
	usrsctp_close(server);
	usrsctp_close(listener);
	run_for(100);
	usrsctp_deregister_address((void *)(intptr_t)1);
	usrsctp_deregister_address((void *)(intptr_t)2);
	usrsctp_deregister_address((void *)(intptr_t)3);
	fprintf(stderr, "stage: finishing usrsctp\n");
	for (elapsed = 0; elapsed < 5000 && usrsctp_finish() != 0; elapsed += 10)
		usrsctp_handle_timers(10);
	if (elapsed >= 5000)
		fail("usrsctp_finish did not complete");

	printf("PASS: late-lookup ASCONF rejected after authenticated DATA\n");
	return (EXIT_SUCCESS);
}
