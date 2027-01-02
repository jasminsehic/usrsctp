/* SPDX-License-Identifier: BSD-3-Clause
 * usrsctp client for native-kernel SCTP interoperability tests.
 */

/* -------------------------------------------------------------------------
 * Shared headers, protocol definitions, validation and socket helpers
 * ------------------------------------------------------------------------- */

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <sched.h>
#include <time.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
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
#define PROGRESS_STREAM 1
#define PROGRESS_SEQUENCE 14
#define FEATURE_PR_TTL_PPID 0x50525431U
#define FEATURE_PR_RTX_PPID 0x50525231U
#define FEATURE_PR_FOLLOWUP_PPID 0x50524631U
#define FEATURE_PR_CONTEXT 0x31415926U
#define FEATURE_PR_STREAM 1
#define FEATURE_PR_TTL_SEQUENCE 100
#define FEATURE_PR_FOLLOWUP_SEQUENCE 101
#define FEATURE_PR_TTL_MS 300
#define I_DATA_ECHO_ACK_SEQUENCE 102
#define ADDED_STREAM 4
#define RESET_SERVER_STREAM 2
#define RESET_CLIENT_STREAM 3
#define ADDED_STREAM_SEQUENCE 15

static uint32_t requested_scheduler = SCTP_SS_ROUND_ROBIN_PACKET;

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


#define MAX_TRACKED_RESET_STREAMS 16
static uint16_t observed_reset_flags[MAX_TRACKED_RESET_STREAMS];

static int
remember_stream_reset_notification(const uint8_t *data, size_t length)
{
    const union sctp_notification *notification =
        (const union sctp_notification *)data;
    const struct sctp_stream_reset_event *reset;
    size_t list_offset = offsetof(struct sctp_stream_reset_event,
                                  strreset_stream_list);
    size_t count, i;

    if (length < list_offset ||
        notification->sn_header.sn_type != SCTP_STREAM_RESET_EVENT) {
        fprintf(stderr, "invalid SCTP stream-reset notification length/type\\n");
        return -1;
    }
    reset = &notification->sn_strreset_event;
    if ((reset->strreset_flags & (SCTP_STREAM_RESET_DENIED |
                                  SCTP_STREAM_RESET_FAILED)) != 0) {
        fprintf(stderr, "SCTP stream reset denied or failed (flags=0x%x)\\n",
                reset->strreset_flags);
        return -1;
    }
    count = (length - list_offset) / sizeof(uint16_t);
    for (i = 0; i < count; i++) {
        uint16_t stream = reset->strreset_stream_list[i];
        if (stream >= MAX_TRACKED_RESET_STREAMS) {
            fprintf(stderr, "SCTP reset notification stream ID out of test range: %u\\n",
                    stream);
            return -1;
        }
        observed_reset_flags[stream] |= reset->strreset_flags;
    }
    fprintf(stderr, "recorded SCTP stream-reset notification flags=0x%x\\n",
            reset->strreset_flags);
    return 0;
}

static int
take_stream_reset_event(uint16_t expected_flags, uint16_t stream)
{
    if (stream >= MAX_TRACKED_RESET_STREAMS ||
        (observed_reset_flags[stream] & expected_flags) == 0) {
        return 0;
    }
    observed_reset_flags[stream] &= (uint16_t)~expected_flags;
    fprintf(stderr, "verified stream-reset notification flags=0x%x stream=%u\\n",
            expected_flags, stream);
    return 1;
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
read_large_pair(struct socket *s, int control_fd,
                const struct sockaddr *control_peer, socklen_t control_peerlen,
                uint8_t *data[LARGE_COUNT], int association_up)
{
    size_t offsets[LARGE_COUNT] = {0, 0};
    unsigned int fragments[LARGE_COUNT] = {0, 0};
    int seen[LARGE_COUNT] = {0, 0};
    int complete[LARGE_COUNT] = {0, 0};
    int interleaved = 0;
    int progress_seen = 0;
    unsigned int total_fragments = 0;

    while (!complete[0] || !complete[1] ||
           (requested_scheduler == SCTP_SS_FIRST_COME && !progress_seen)) {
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
            union sctp_notification *notification;
            if ((size_t)length < sizeof(struct sctp_tlv)) {
                fprintf(stderr, "truncated notification while receiving I-DATA\n");
                return -1;
            }
            notification = (union sctp_notification *)chunk;
            if (notification->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
                (size_t)length >= sizeof(struct sctp_assoc_change)) {
                fprintf(stderr, "association change while receiving I-DATA: state=%u error=%u\n",
                        (unsigned int)notification->sn_assoc_change.sac_state,
                        (unsigned int)notification->sn_assoc_change.sac_error);
            } else {
                fprintf(stderr, "notification while receiving I-DATA: type=%u length=%ld\n",
                        (unsigned int)notification->sn_header.sn_type, (long)length);
            }
            return -1;
        }
        if (!association_up || info_type != SCTP_RECVV_RCVINFO) {
            fprintf(stderr, "I-DATA receive metadata type mismatch\n");
            return -1;
        }
        if ((size_t)length == SIZE) {
            uint32_t magic;
            uint16_t value, sequence;
            memcpy(&magic, chunk, 4);
            memcpy(&value, chunk + 8, 2);
            sequence = ntohs(value);
            if (progress_seen || !(message_flags & MSG_EOR) ||
                ri.rcv_sid != PROGRESS_STREAM || ri.rcv_ppid != htonl(MAGIC) ||
                ri.rcv_context != CLIENT_CONTEXT || (ri.rcv_flags & SCTP_UNORDERED) ||
                ntohl(magic) != MAGIC || chunk[4] != 1 || chunk[5] != 2 ||
                sequence != PROGRESS_SEQUENCE ||
                memcmp(chunk + HEADER, "SCTPTEST", 8) != 0) {
                fprintf(stderr, "cross-stream progress response validation failed\n");
                return -1;
            }
            progress_seen = 1;
            continue;
        }
        if (ri.rcv_ppid != htonl(MAGIC) || ri.rcv_context != CLIENT_CONTEXT ||
            (ri.rcv_flags & SCTP_UNORDERED)) {
            fprintf(stderr, "I-DATA metadata mismatch: info=%u flags=0x%x sid=%u ppid=0x%x context=0x%x rcvflags=0x%x length=%ld\n",
                    info_type, message_flags, ri.rcv_sid, (unsigned int)ntohl(ri.rcv_ppid),
                    ri.rcv_context, ri.rcv_flags, (long)length);
            return -1;
        }
        if (ri.rcv_sid == LARGE_STREAM_0) index = 0;
        else if (ri.rcv_sid == LARGE_STREAM_1) index = 1;
        else {
            fprintf(stderr, "unexpected stream %u during I-DATA pair\n", ri.rcv_sid);
            return -1;
        }
        fprintf(stderr, "I-DATA receive fragment stream=%u ssn=%u offset=%lu length=%ld "
                "eor=%d tsn=%u cumtsn=%u\n",
                ri.rcv_sid, ri.rcv_ssn, (unsigned long)offsets[index],
                (long)length, (message_flags & MSG_EOR) != 0,
                ri.rcv_tsn, ri.rcv_cumtsn);
        if (complete[index] || offsets[index] + (size_t)length > LARGE_SIZE) {
            fprintf(stderr, "duplicate or oversized I-DATA fragment: stream=%u index=%d "
                    "complete=%d offset=%lu length=%lu flags=0x%x fragments=%u\n",
                    ri.rcv_sid, index, complete[index],
                    (unsigned long)offsets[index], (unsigned long)length,
                    message_flags, fragments[index]);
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
            if (index == 0) {
                uint8_t ack[SIZE];
                make_message(ack, 7, PROGRESS_STREAM,
                             I_DATA_ECHO_ACK_SEQUENCE, 0);
                if (sendto(control_fd, ack, sizeof(ack), 0,
                           control_peer, control_peerlen) != SIZE) {
                    perror("sendto I-DATA test-control acknowledgement");
                    return -1;
                }
                fprintf(stderr, "sent test-control UDP acknowledgement after complete kernel I-DATA echo on stream=%u\n",
                        large_stream(index));
            }
        } else if (offsets[index] == LARGE_SIZE) {
            fprintf(stderr, "I-DATA message reached expected length without MSG_EOR\n");
            return -1;
        }
    }
    if (!progress_seen) {
        fprintf(stderr, "I-DATA progress response was not received\n");
        return -1;
    }
    {
        int valid0 = validate_large_message(data[0], 2, 0);
        int valid1 = validate_large_message(data[1], 2, 1);
        if (valid0 != 0 || valid1 != 0) {
            fprintf(stderr, "I-DATA reassembly: interleaved=%d seen=%d/%d complete=%d/%d offsets=%lu/%lu fragments=%u/%u valid=%d/%d\n",
                    interleaved, seen[0], seen[1], complete[0], complete[1],
                    (unsigned long)offsets[0], (unsigned long)offsets[1],
                    fragments[0], fragments[1], valid0, valid1);
            return -1;
        }
        fprintf(stderr, "I-DATA echo delivery: interleaved=%d progress=%d fragments=%u/%u\n",
                interleaved, progress_seen, fragments[0], fragments[1]);
    }
    return (int)total_fragments;
}

static int
read_data_message(struct socket *s, uint8_t *data, size_t capacity,
                  struct sctp_rcvinfo *ri, int *association_up,
                  int *interleaving_supported);

static int
wait_for_added_stream(struct socket *s, uint16_t initial_in, uint16_t initial_out, uint16_t target_in, uint16_t target_out)
{
    uint8_t data[256];
    uint16_t inbound_streams = initial_in;
    uint16_t outbound_streams = initial_out;

    while (inbound_streams < target_in || outbound_streams < target_out) {
        struct sctp_rcvinfo ri;
        socklen_t info_length = sizeof(ri);
        unsigned int info_type = SCTP_RECVV_RCVINFO;
        int message_flags = 0;
        ssize_t length;

        memset(&ri, 0, sizeof(ri));
        length = usrsctp_recvv(s, data, sizeof(data), NULL, NULL, &ri,
                               &info_length, &info_type, &message_flags);
        if (length < 0) {
            perror("usrsctp_recvv stream change");
            return -1;
        }
        if (!(message_flags & MSG_NOTIFICATION) ||
            (size_t)length < sizeof(struct sctp_tlv)) {
            fprintf(stderr, "expected SCTP stream-change notification\n");
            return -1;
        }
        {
            union sctp_notification *notification =
                (union sctp_notification *)data;
            struct sctp_stream_change_event *change =
                &notification->sn_strchange_event;

            if (notification->sn_header.sn_type != SCTP_STREAM_CHANGE_EVENT ||
                (size_t)length < sizeof(*change)) {
                fprintf(stderr, "unexpected stream-change notification: type=%u length=%ld\n",
                        (unsigned int)notification->sn_header.sn_type, (long)length);
                return -1;
            }
            if ((change->strchange_flags &
                 (SCTP_STREAM_CHANGE_DENIED | SCTP_STREAM_CHANGE_FAILED)) != 0 ||
                change->strchange_instrms < inbound_streams ||
                change->strchange_outstrms < outbound_streams ||
                change->strchange_instrms > target_in ||
                change->strchange_outstrms > target_out) {
                fprintf(stderr, "SCTP stream addition failed: flags=0x%x in=%u out=%u\n",
                        change->strchange_flags, change->strchange_instrms,
                        change->strchange_outstrms);
                return -1;
            }
            inbound_streams = change->strchange_instrms;
            outbound_streams = change->strchange_outstrms;
            fprintf(stderr, "stream-change progress: inbound=%u outbound=%u\n",
                    inbound_streams, outbound_streams);
        }
    }
    puts("PASS stream reconfiguration: added one inbound and outbound stream");
    return 0;
}


static int
wait_for_stream_reset_event(struct socket *s, uint16_t expected_flags,
                            uint16_t stream)
{
    uint8_t data[512];

    for (;;) {
        if (take_stream_reset_event(expected_flags, stream)) return 0;
        struct sctp_rcvinfo ri;
        socklen_t info_length = sizeof(ri);
        unsigned int info_type = SCTP_RECVV_RCVINFO;
        int message_flags = 0;
        ssize_t length;

        memset(&ri, 0, sizeof(ri));
        length = usrsctp_recvv(s, data, sizeof(data), NULL, NULL, &ri,
                               &info_length, &info_type, &message_flags);
        if (length < 0) {
            perror("usrsctp_recvv stream reset notification");
            return -1;
        }
        if (!(message_flags & MSG_NOTIFICATION)) {
            fprintf(stderr, "expected SCTP stream-reset notification\\n");
            return -1;
        }
        if (remember_stream_reset_notification(data, (size_t)length) < 0) {
            return -1;
        }
        if (take_stream_reset_event(expected_flags, stream)) return 0;
    }
}

#define AUTH_RECONFIG_CHUNK 130
#define AUTH_KEY_NUMBER 1
static const uint8_t auth_shared_key[] = "kernel-sctp-auth-test-key-v1";

static int
configure_client_auth(struct socket *s)
{
    struct sctp_authkey *key;
    struct sctp_authkeyid active_key;
    struct sctp_authchunk chunk;
    struct sctp_assoc_value auth_supported;
    size_t key_length = sizeof(auth_shared_key) - 1U;
    size_t option_length = sizeof(*key) + key_length;

    memset(&auth_supported, 0, sizeof(auth_supported));
    auth_supported.assoc_id = SCTP_FUTURE_ASSOC;
    auth_supported.assoc_value = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_AUTH_SUPPORTED,
                           &auth_supported, sizeof(auth_supported)) < 0) {
        perror("usrsctp SCTP_AUTH_SUPPORTED");
        return -1;
    }

    key = (struct sctp_authkey *)calloc(1, option_length);
    if (key == NULL) return -1;
    key->sca_assoc_id = SCTP_FUTURE_ASSOC;
    key->sca_keynumber = AUTH_KEY_NUMBER;
    key->sca_keylength = (uint16_t)key_length;
    memcpy(key->sca_key, auth_shared_key, key_length);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_AUTH_KEY,
                           key, (socklen_t)option_length) < 0) {
        perror("usrsctp SCTP_AUTH_KEY");
        free(key);
        return -1;
    }
    free(key);

    memset(&active_key, 0, sizeof(active_key));
    active_key.scact_assoc_id = SCTP_FUTURE_ASSOC;
    active_key.scact_keynumber = AUTH_KEY_NUMBER;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_AUTH_ACTIVE_KEY,
                           &active_key, sizeof(active_key)) < 0) {
        perror("usrsctp SCTP_AUTH_ACTIVE_KEY");
        return -1;
    }
    chunk.sauth_chunk = AUTH_RECONFIG_CHUNK;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
                           &chunk, sizeof(chunk)) < 0) {
        perror("usrsctp SCTP_AUTH_CHUNK RE-CONFIG");
        return -1;
    }
    chunk.sauth_chunk = 193; /* ASCONF */
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
                           &chunk, sizeof(chunk)) < 0) {
        perror("usrsctp SCTP_AUTH_CHUNK ASCONF");
        return -1;
    }
    chunk.sauth_chunk = 128; /* ASCONF-ACK */
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_AUTH_CHUNK,
                           &chunk, sizeof(chunk)) < 0) {
        perror("usrsctp SCTP_AUTH_CHUNK ASCONF-ACK");
        return -1;
    }
    return 0;
}

static int
verify_client_auth(struct socket *s)
{
    uint8_t storage[sizeof(struct sctp_authchunks) + 64];
    struct sctp_authchunks *chunks = (struct sctp_authchunks *)storage;
    socklen_t length;
    unsigned int i;
    struct sctp_assoc_value supported;

    memset(&supported, 0, sizeof(supported));
    supported.assoc_id = SCTP_CURRENT_ASSOC;
    length = sizeof(supported);
    if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_AUTH_SUPPORTED,
                           &supported, &length) < 0 || supported.assoc_value == 0) {
        fprintf(stderr, "usrsctp peer did not negotiate SCTP-AUTH support\\n");
        return -1;
    }
    memset(storage, 0, sizeof(storage));
    chunks->gauth_assoc_id = SCTP_CURRENT_ASSOC;
    length = sizeof(storage);
    if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_PEER_AUTH_CHUNKS,
                           chunks, &length) < 0) {
        perror("usrsctp SCTP_PEER_AUTH_CHUNKS");
        return -1;
    }
    if (length < offsetof(struct sctp_authchunks, gauth_chunks) ||
        length > sizeof(storage)) return -1;
    for (i = 0; i < (unsigned int)(length - offsetof(struct sctp_authchunks, gauth_chunks)); i++) {
        if (chunks->gauth_chunks[i] == AUTH_RECONFIG_CHUNK) {
            puts("PASS SCTP-AUTH: peer requires authenticated RE-CONFIG chunks");
            return 0;
        }
    }
    fprintf(stderr, "peer AUTH chunk list does not include RE-CONFIG\\n");
    return -1;
}

static int
wait_for_client_outstanding_data(struct socket *s)
{
    unsigned int attempt;

    for (attempt = 0; attempt < 10; attempt++) {
        struct sctp_status status;
        socklen_t length = sizeof(status);

        memset(&status, 0, sizeof(status));
        if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                               &status, &length) < 0) {
            perror("SCTP_STATUS while waiting for reset quiescence");
            return -1;
        }
        if (status.sstat_state != SCTP_ESTABLISHED) {
            fprintf(stderr, "association left ESTABLISHED before stream reset (state=%u)\\n",
                    (unsigned int)status.sstat_state);
            return -1;
        }
        if (status.sstat_unackdata == 0) {
            return 0;
        }
        sleep(1);
    }
    fprintf(stderr, "outgoing DATA did not drain before stream reset\\n");
    return -1;
}

static int
test_kernel_stream_reset(struct socket *s)
{
    struct sctp_rcvinfo ri;
    uint8_t message[SIZE];
    int association_up = 1;
    int interleaving_supported = 1;
    int length;
    uint32_t magic;
    uint16_t value, sequence;

    length = read_data_message(s, message, sizeof(message), &ri,
                               &association_up, &interleaving_supported);
    if (length != SIZE) return -1;
    memcpy(&magic, message, 4);
    memcpy(&value, message + 6, 2);
    memcpy(&sequence, message + 8, 2);
    if (ntohl(magic) != MAGIC || message[4] != 1 || message[5] != 2 ||
        ntohs(value) != RESET_SERVER_STREAM || ntohs(sequence) != 700 ||
        ri.rcv_sid != RESET_SERVER_STREAM || ri.rcv_ssn != 0 ||
        ri.rcv_ppid != htonl(MAGIC) || ri.rcv_context != CLIENT_CONTEXT ||
        memcmp(message + HEADER, "SCTPTEST", 8) != 0) {
        fprintf(stderr, "kernel-originated reset probe validation failed\\n");
        return -1;
    }
    if (wait_for_stream_reset_event(s, SCTP_STREAM_RESET_INCOMING_SSN,
                                    RESET_SERVER_STREAM) < 0) {
        return -1;
    }
    puts("PASS kernel-originated stream reset: incoming SSN reset to zero");
    return 0;
}

static int
test_client_stream_reset(struct socket *s, int control_fd)
{
    uint8_t reset_storage[offsetof(struct sctp_reset_streams, srs_stream_list) +
                          sizeof(uint16_t)];
    struct sctp_reset_streams *reset =
        (struct sctp_reset_streams *)reset_storage;
    struct sctp_sndinfo si;
    struct sctp_rcvinfo ri;
    uint8_t message[SIZE];
    int association_up = 1;
    int interleaving_supported = 1;
    int length;
    uint16_t server_stream_ssn;
    uint32_t magic;
    uint16_t value, sequence;

    length = read_data_message(s, message, sizeof(message), &ri,
                               &association_up, &interleaving_supported);
    if (length != SIZE) return -1;
    memcpy(&magic, message, 4);
    memcpy(&value, message + 6, 2);
    memcpy(&sequence, message + 8, 2);
    if (ntohl(magic) != MAGIC || message[4] != 1 || message[5] != 2 ||
        ntohs(value) != RESET_CLIENT_STREAM || ntohs(sequence) != 702 ||
        ri.rcv_sid != RESET_CLIENT_STREAM || ri.rcv_ppid != htonl(MAGIC) ||
        ri.rcv_context != CLIENT_CONTEXT ||
        memcmp(message + HEADER, "SCTPTEST", 8) != 0) {
        fprintf(stderr, "pre-reset kernel probe validation failed\\n");
        return -1;
    }
    server_stream_ssn = ri.rcv_ssn;

    if (wait_for_client_outstanding_data(s) < 0) return -1;
    memset(reset_storage, 0, sizeof(reset_storage));
    reset->srs_assoc_id = SCTP_CURRENT_ASSOC;
    reset->srs_flags = SCTP_STREAM_RESET_OUTGOING;
    reset->srs_number_streams = 1;
    reset->srs_stream_list[0] = RESET_CLIENT_STREAM;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_RESET_STREAMS,
                           reset, sizeof(reset_storage)) < 0) {
        perror("SCTP_RESET_STREAMS outgoing");
        return -1;
    }
    if (wait_for_stream_reset_event(s, SCTP_STREAM_RESET_OUTGOING_SSN,
                                    RESET_CLIENT_STREAM) < 0) {
        return -1;
    }
    {
        uint8_t ready[SIZE];
        uint32_t ready_magic;
        uint16_t ready_stream, ready_sequence, ready_flags;
        ssize_t ready_length = recv(control_fd, ready, sizeof(ready), 0);

        if (ready_length != SIZE) {
            if (ready_length < 0) perror("recv client-reset readiness");
            else fprintf(stderr, "client-reset readiness has wrong length\\n");
            return -1;
        }
        memcpy(&ready_magic, ready, 4);
        memcpy(&ready_stream, ready + 6, 2);
        memcpy(&ready_sequence, ready + 8, 2);
        memcpy(&ready_flags, ready + 10, 2);
        if (ntohl(ready_magic) != MAGIC || ready[4] != 1 || ready[5] != 8 ||
            ntohs(ready_stream) != RESET_CLIENT_STREAM ||
            ntohs(ready_sequence) != 703 || ntohs(ready_flags) != 0 ||
            memcmp(ready + HEADER, "SCTPTEST", 8) != 0) {
            fprintf(stderr, "invalid client-reset readiness message\n");
            return -1;
        }
    }
    {
        int no_delay = 1;
        socklen_t option_length = sizeof(no_delay);
        int actual_no_delay = 0;

        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_NODELAY,
                               &no_delay, sizeof(no_delay)) < 0 ||
            usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_NODELAY,
                               &actual_no_delay, &option_length) < 0 ||
            actual_no_delay != 1) {
            fprintf(stderr, "SCTP_NODELAY could not be enabled before reset-stream reuse\\n");
            return -1;
        }
    }
    make_message(message, 1, RESET_CLIENT_STREAM, 701, 0);
    memset(&si, 0, sizeof(si));
    si.snd_sid = RESET_CLIENT_STREAM;
    si.snd_ppid = htonl(MAGIC);
    si.snd_context = CLIENT_CONTEXT;
    if (usrsctp_sendv(s, message, sizeof(message), NULL, 0, &si, sizeof(si),
                      SCTP_SENDV_SNDINFO, 0) != SIZE) {
        perror("usrsctp_sendv post-reset stream message");
        return -1;
    }
    {
        struct sctp_status status;
        socklen_t status_length = sizeof(status);
        memset(&status, 0, sizeof(status));
        if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                               &status, &status_length) < 0) {
            perror("SCTP_STATUS after post-reset send");
            return -1;
        }
        fprintf(stderr, "post-reset client send status: state=%u unackdata=%u penddata=%u streams=%u/%u\\n",
                (unsigned int)status.sstat_state, (unsigned int)status.sstat_unackdata,
                (unsigned int)status.sstat_penddata, (unsigned int)status.sstat_instrms,
                (unsigned int)status.sstat_outstrms);
    }
    length = read_data_message(s, message, sizeof(message), &ri,
                               &association_up, &interleaving_supported);
    if (length != SIZE) return -1;
    memcpy(&magic, message, 4);
    memcpy(&value, message + 6, 2);
    memcpy(&sequence, message + 8, 2);
    if (ntohl(magic) != MAGIC || message[4] != 1 || message[5] != 2 ||
        ntohs(value) != RESET_CLIENT_STREAM || ntohs(sequence) != 701 ||
        ri.rcv_sid != RESET_CLIENT_STREAM ||
        ri.rcv_ssn != (uint16_t)(server_stream_ssn + 1U) ||
        ri.rcv_ppid != htonl(MAGIC) || ri.rcv_context != CLIENT_CONTEXT ||
        memcmp(message + HEADER, "SCTPTEST", 8) != 0) {
        fprintf(stderr, "post-reset echo validation failed (sid=%u ssn=%u)\\n",
                ri.rcv_sid, ri.rcv_ssn);
        return -1;
    }
    puts("PASS client-originated stream reset: outgoing SSN reset and stream reused");
    return 0;
}


static int
test_added_stream(struct socket *s)
{
    struct sctp_add_streams add;
    struct sctp_sndinfo si;
    struct sctp_status status;
    socklen_t status_length;
    struct sctp_rcvinfo ri;
    uint8_t message[SIZE];
    int association_up = 1;
    int interleaving_supported = 1;
    int length;
    uint32_t magic;
    uint16_t value;

    memset(&add, 0, sizeof(add));
    add.sas_assoc_id = SCTP_CURRENT_ASSOC;
    add.sas_outstrms = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_ADD_STREAMS,
                           &add, sizeof(add)) < 0) {
        perror("SCTP_ADD_STREAMS outbound");
        return -1;
    }
    if (wait_for_added_stream(s, 4, 4, 4, 5) < 0) return -1;

    memset(&add, 0, sizeof(add));
    add.sas_assoc_id = SCTP_CURRENT_ASSOC;
    add.sas_instrms = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_ADD_STREAMS,
                           &add, sizeof(add)) < 0) {
        perror("SCTP_ADD_STREAMS inbound");
        return -1;
    }
    if (wait_for_added_stream(s, 4, 5, 5, 5) < 0) return -1;
    memset(&status, 0, sizeof(status));
    status_length = sizeof(status);
    if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                           &status, &status_length) < 0) {
        perror("SCTP_STATUS after stream addition");
        return -1;
    }
    if (status.sstat_instrms != 5 || status.sstat_outstrms != 5) {
        fprintf(stderr, "SCTP_STATUS after stream addition: inbound=%u outbound=%u\n",
                status.sstat_instrms, status.sstat_outstrms);
        return -1;
    }
    fprintf(stderr, "SCTP_STATUS confirms five inbound and outbound streams\n");

    make_message(message, 1, ADDED_STREAM, ADDED_STREAM_SEQUENCE, 0);
    memset(&si, 0, sizeof(si));
    si.snd_sid = ADDED_STREAM;
    si.snd_ppid = htonl(MAGIC);
    si.snd_context = 0xabcdef15U;
    if (usrsctp_sendv(s, message, sizeof(message), NULL, 0, &si, sizeof(si),
                      SCTP_SENDV_SNDINFO, 0) != SIZE) {
        perror("usrsctp_sendv added stream");
        return -1;
    }
    fprintf(stderr, "queued stream-4 test message (%u bytes)\n", (unsigned int)SIZE);
    length = read_data_message(s, message, sizeof(message), &ri,
                               &association_up, &interleaving_supported);
    if (length != SIZE) return -1;
    memcpy(&magic, message, 4);
    memcpy(&value, message + 6, 2);
    if (ntohl(magic) != MAGIC || message[4] != 1 || message[5] != 2 ||
        ntohs(value) != ADDED_STREAM || ri.rcv_sid != ADDED_STREAM ||
        ri.rcv_ppid != htonl(MAGIC) ||
        ri.rcv_context != CLIENT_CONTEXT ||
        memcmp(message + HEADER, "SCTPTEST", 8) != 0) {
        fprintf(stderr, "newly added SCTP stream data validation failed\n");
        return -1;
    }
    puts("PASS stream reconfiguration: newly added stream carried validated data");
    return 0;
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
            if (notification->sn_header.sn_type == SCTP_STREAM_RESET_EVENT) {
                if (remember_stream_reset_notification(data, (size_t)length) < 0) {
                    return -1;
                }
                continue;
            }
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
                fprintf(stderr, "\n");
            }
            if (notification->sn_assoc_change.sac_state != SCTP_COMM_UP) {
                fprintf(stderr, "SCTP association did not reach COMM_UP (state=%u)\n",
                        (unsigned int)notification->sn_assoc_change.sac_state);
                return -1;
            }
            if (*interleaving_supported) {
                struct sctp_assoc_value option;
                socklen_t option_length = sizeof(option);
                option.assoc_id = SCTP_CURRENT_ASSOC;
                if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_PLUGGABLE_SS,
                                       &option, &option_length) < 0) {
                    perror("getsockopt SCTP_PLUGGABLE_SS current association");
                    return -1;
                }
                fprintf(stderr, "usrsctp association scheduler=%u expected=%u\n",
                        option.assoc_value, requested_scheduler);
                if (option.assoc_value != requested_scheduler) {
                    fprintf(stderr, "usrsctp association scheduler read-back mismatch\n");
                    return -1;
                }
                option.assoc_id = SCTP_CURRENT_ASSOC;
                if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_MAX_BURST,
                                       &option, &option_length) < 0) {
                    perror("getsockopt SCTP_MAX_BURST current association");
                    return -1;
                }
                fprintf(stderr, "usrsctp association max-burst=%u expected=1\n",
                        option.assoc_value);
                if (option.assoc_value != 1) {
                    fprintf(stderr, "usrsctp association max-burst read-back mismatch\n");
                    return -1;
                }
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


/* -------------------------------------------------------------------------
 * Connected-association feature tests
 * ------------------------------------------------------------------------- */

static int
run(const char *ip, uint16_t port, uint16_t local_udp, uint16_t remote_udp, int test_idata, int skip_idata, int test_reconfig, int test_stream_add, int test_kernel_reset, int test_client_reset, int test_auth, int test_pr_sctp, int test_pr_sctp_rtx, uint32_t scheduler)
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
    int control_fd = -1;
    struct sockaddr_storage control_peer;
    uint8_t *large_out[LARGE_COUNT] = {NULL, NULL};
    uint8_t *large_in[LARGE_COUNT] = {NULL, NULL};
    int rc = 1;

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
    usrsctp_init(local_udp, NULL, debug_printf_stack);
#ifdef SCTP_DEBUG
    usrsctp_sysctl_set_sctp_debug_on(0x00010000U); /* SCTP_DEBUG_ASCONF1 */
#endif
    control_peer = peer;
    if ((test_idata && !skip_idata) || test_reconfig) {
        struct timeval control_timeout = { 15, 0 };
        if (port > UINT16_MAX - 1000U || local_udp > UINT16_MAX - 1000U) {
            fprintf(stderr, "SCTP test-control port overflow\\n");
            goto out;
        }
        if (peer.ss_family == AF_INET) {
            struct sockaddr_in local_control;
            memset(&local_control, 0, sizeof(local_control));
#if defined(__FreeBSD__)
            local_control.sin_len = sizeof(local_control);
#endif
            local_control.sin_family = AF_INET;
            local_control.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            local_control.sin_port = htons((uint16_t)(local_udp + 1000U));
            ((struct sockaddr_in *)&control_peer)->sin_port = htons((uint16_t)(port + 1000U));
            control_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (control_fd < 0 || bind(control_fd, (struct sockaddr *)&local_control,
                                       sizeof(local_control)) < 0) {
                perror("SCTP test-control IPv4 socket/bind");
                if (control_fd >= 0) close(control_fd);
                control_fd = -1;
                goto out;
            }
        } else {
            struct sockaddr_in6 local_control;
            memset(&local_control, 0, sizeof(local_control));
#if defined(__FreeBSD__)
            local_control.sin6_len = sizeof(local_control);
#endif
            local_control.sin6_family = AF_INET6;
            local_control.sin6_addr = in6addr_loopback;
            local_control.sin6_port = htons((uint16_t)(local_udp + 1000U));
            ((struct sockaddr_in6 *)&control_peer)->sin6_port = htons((uint16_t)(port + 1000U));
            control_fd = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
            if (control_fd < 0 || bind(control_fd, (struct sockaddr *)&local_control,
                                       sizeof(local_control)) < 0) {
                perror("SCTP test-control IPv6 socket/bind");
                if (control_fd >= 0) close(control_fd);
                control_fd = -1;
                goto out;
            }
        }
        if (setsockopt(control_fd, SOL_SOCKET, SO_RCVTIMEO,
                       &control_timeout, sizeof(control_timeout)) < 0) {
            perror("SCTP test-control receive timeout");
            goto out;
        }
    }
    usrsctp_sysctl_set_sctp_blackhole(2);
    usrsctp_sysctl_set_sctp_no_csum_on_loopback(0);
    s = usrsctp_socket(peer.ss_family, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
    if (s == NULL) {
        perror("usrsctp_socket");
        goto out;
    }
    if (test_auth && configure_client_auth(s) < 0) goto out;
    memset(&init, 0, sizeof(init));
    init.sinit_num_ostreams = 4;
    init.sinit_max_instreams = 16;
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
    if (test_idata) {
        int partial_point = PARTIAL_DELIVERY_POINT;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PARTIAL_DELIVERY_POINT,
                               &partial_point, sizeof(partial_point)) < 0) {
            perror("SCTP_PARTIAL_DELIVERY_POINT");
            goto out;
        }
    }
    {
        struct sctp_assoc_value option;
        if (test_idata) {
            int interleave = 2;
            if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_FRAGMENT_INTERLEAVE, &interleave, sizeof(interleave)) < 0) { perror("SCTP_FRAGMENT_INTERLEAVE"); goto out; }
            option.assoc_id = SCTP_FUTURE_ASSOC; option.assoc_value = 1;
            if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INTERLEAVING_SUPPORTED, &option, sizeof(option)) < 0) { perror("SCTP_INTERLEAVING_SUPPORTED"); goto out; }
        }
            option.assoc_id = SCTP_FUTURE_ASSOC; option.assoc_value = scheduler;
            if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PLUGGABLE_SS, &option, sizeof(option)) < 0) { perror("SCTP_PLUGGABLE_SS selected scheduler"); goto out; }
            if (test_idata) {
                option.assoc_id = SCTP_FUTURE_ASSOC;
                option.assoc_value = 1;
                if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_MAX_BURST,
                                       &option, sizeof(option)) < 0) {
                    perror("SCTP_MAX_BURST I-DATA one-packet burst");
                    goto out;
                }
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
    if (test_pr_sctp) {
        event.se_type = SCTP_SEND_FAILED_EVENT;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
            perror("SCTP_EVENT send-failed");
            goto out;
        }
    }
    if (test_reconfig) {
        event.se_type = SCTP_STREAM_CHANGE_EVENT;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) { perror("SCTP_EVENT stream change"); goto out; }
        event.se_type = SCTP_STREAM_RESET_EVENT;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) { perror("SCTP_EVENT stream reset"); goto out; }
        {
            struct sctp_assoc_value reset;
            reset.assoc_id = SCTP_FUTURE_ASSOC;
            reset.assoc_value = SCTP_ENABLE_RESET_STREAM_REQ | SCTP_ENABLE_CHANGE_ASSOC_REQ;
            if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_ENABLE_STREAM_RESET, &reset, sizeof(reset)) < 0) { perror("SCTP_ENABLE_STREAM_RESET"); goto out; }
        }
    }
    memset(&enc, 0, sizeof(enc));
    enc.sue_address.ss_family = peer.ss_family;
    enc.sue_port = htons(remote_udp);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                           &enc, sizeof(enc)) < 0) {
        perror("SCTP_REMOTE_UDP_ENCAPS_PORT");
        goto out;
    }
    if (usrsctp_connect(s, (struct sockaddr *)&peer, peerlen) < 0) {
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
        si.snd_flags = (flags ? SCTP_UNORDERED : 0) |
                       (test_idata ? SCTP_EOR : 0);
        si.snd_ppid = htonl(MAGIC);
        si.snd_context = i + 1;
        if (usrsctp_sendv(s, msg, sizeof(msg), NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) != SIZE) {
            perror("usrsctp_sendv");
            goto out;
        }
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
    if (test_idata && !interleaving_supported) { fprintf(stderr, "missing I-DATA negotiation\n"); goto out; }
    if (!test_idata && interleaving_supported) { fprintf(stderr, "unexpected I-DATA negotiation in reconfiguration-only association\n"); goto out; }
    if (seen != (uint16_t)((1U << COUNT) - 1)) {
        fprintf(stderr, "not all SCTP responses were received\n");
        goto out;
    }

    if (test_idata && !skip_idata) {
        for (i = 0; i < LARGE_COUNT; i++) {
            large_out[i] = (uint8_t *)malloc(LARGE_SIZE);
            large_in[i] = (uint8_t *)malloc(LARGE_SIZE);
            if (large_out[i] == NULL || large_in[i] == NULL) {
                perror("malloc I-DATA message");
                goto out;
            }
            make_large_message(large_out[i], 1, i);
        }
        /*
         * Keep both user messages open while alternating partial sends across
         * streams. Complete messages queued sequentially do not guarantee that
         * the scheduler has competing partial messages to interleave.
         */
        {
            uint32_t explicit_eor = 1;
            if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EXPLICIT_EOR,
                                   &explicit_eor, sizeof(explicit_eor)) < 0) {
                perror("SCTP_EXPLICIT_EOR for I-DATA scheduling");
                goto out;
            }
        }
        {
            uint8_t progress[SIZE];
            struct sctp_sndinfo si;
            make_message(progress, 1, PROGRESS_STREAM, PROGRESS_SEQUENCE, 0);
            memset(&si, 0, sizeof(si));
            si.snd_sid = PROGRESS_STREAM;
            si.snd_flags = SCTP_EOR;
            si.snd_ppid = htonl(MAGIC);
            si.snd_context = 0xabcdef10U;
            if (usrsctp_sendv(s, progress, sizeof(progress), NULL, 0,
                              &si, sizeof(si), SCTP_SENDV_SNDINFO, 0) != SIZE) {
                perror("usrsctp_sendv cross-stream progress");
                goto out;
            }
        }
        {
            size_t offset;
            for (offset = 0; offset < LARGE_SIZE; offset += PARTIAL_DELIVERY_POINT) {
                for (i = 0; i < LARGE_COUNT; i++) {
                    struct sctp_sndinfo si;
                    size_t fragment_length = LARGE_SIZE - offset;
                    if (fragment_length > PARTIAL_DELIVERY_POINT) {
                        fragment_length = PARTIAL_DELIVERY_POINT;
                    }
                    memset(&si, 0, sizeof(si));
                    si.snd_sid = large_stream(i);
                    si.snd_ppid = htonl(MAGIC);
                    si.snd_context = 0xabcdef01U + i;
                    if (offset + fragment_length == LARGE_SIZE) {
                        si.snd_flags = SCTP_EOR;
                    }
                    if (usrsctp_sendv(s, large_out[i] + offset, fragment_length,
                                      NULL, 0, &si, sizeof(si),
                                      SCTP_SENDV_SNDINFO, 0) !=
                        (ssize_t)fragment_length) {
                        perror("usrsctp_sendv partial I-DATA message");
                        goto out;
                    }
                    fprintf(stderr, "queued partial I-DATA fragment stream=%u "
                            "offset=%lu bytes=%lu eor=%d\n",
                            si.snd_sid, (unsigned long)offset,
                            (unsigned long)fragment_length,
                            (si.snd_flags & SCTP_EOR) != 0);
                }
            }
        }
    }

    if (test_pr_sctp) {
        uint8_t abandoned[SIZE], followup[SIZE];
        struct sctp_sendv_spa spa;
        struct sctp_sndinfo si;
        int send_failed_seen = 0;
        int followup_seen = 0;

        make_message(abandoned, 1, FEATURE_PR_STREAM, FEATURE_PR_TTL_SEQUENCE, 0);
        memset(&spa, 0, sizeof(spa));
        spa.sendv_flags = SCTP_SEND_SNDINFO_VALID | SCTP_SEND_PRINFO_VALID;
        spa.sendv_sndinfo.snd_sid = FEATURE_PR_STREAM;
        spa.sendv_sndinfo.snd_ppid = htonl(test_pr_sctp_rtx ? FEATURE_PR_RTX_PPID : FEATURE_PR_TTL_PPID);
        spa.sendv_sndinfo.snd_context = FEATURE_PR_CONTEXT;
        spa.sendv_prinfo.pr_policy = test_pr_sctp_rtx ?
            SCTP_PR_SCTP_RTX : SCTP_PR_SCTP_TTL;
        spa.sendv_prinfo.pr_value = test_pr_sctp_rtx ? 0 : FEATURE_PR_TTL_MS;
        if (usrsctp_sendv(s, abandoned, sizeof(abandoned), NULL, 0,
                          &spa, sizeof(spa), SCTP_SENDV_SPA, 0) != SIZE) {
            perror("usrsctp_sendv PR-SCTP message");
            goto out;
        }
        fprintf(stderr, "queued PR-SCTP %s message ppid=0x%08x value=%u\n",
                test_pr_sctp_rtx ? "RTX" : "TTL",
                test_pr_sctp_rtx ? FEATURE_PR_RTX_PPID : FEATURE_PR_TTL_PPID,
                test_pr_sctp_rtx ? 0U : FEATURE_PR_TTL_MS);

        /* Let the deliberately dropped message expire and emit FORWARD-TSN. */
        sleep(2);
        make_message(followup, 5, FEATURE_PR_STREAM,
                     FEATURE_PR_FOLLOWUP_SEQUENCE, 0);
        memset(&si, 0, sizeof(si));
        si.snd_sid = FEATURE_PR_STREAM;
        si.snd_ppid = htonl(FEATURE_PR_FOLLOWUP_PPID);
        si.snd_context = FEATURE_PR_CONTEXT + 1;
        if (usrsctp_sendv(s, followup, sizeof(followup), NULL, 0,
                          &si, sizeof(si), SCTP_SENDV_SNDINFO, 0) != SIZE) {
            perror("usrsctp_sendv reliable PR-SCTP successor");
            goto out;
        }

        while (!send_failed_seen || !followup_seen) {
            uint8_t received[SIZE + 256];
            struct sctp_rcvinfo ri;
            socklen_t info_length = sizeof(ri);
            unsigned int info_type = SCTP_RECVV_RCVINFO;
            int message_flags = 0;
            ssize_t length;

            memset(&ri, 0, sizeof(ri));
            length = usrsctp_recvv(s, received, sizeof(received), NULL, NULL,
                                   &ri, &info_length, &info_type, &message_flags);
            if (length < 0) {
                perror("usrsctp_recvv PR-SCTP result");
                goto out;
            }
            if (length == 0) {
                fprintf(stderr, "EOF before PR-SCTP failure and successor were verified\n");
                goto out;
            }
            if (message_flags & MSG_NOTIFICATION) {
                union sctp_notification *notification =
                    (union sctp_notification *)received;
                if ((size_t)length < sizeof(struct sctp_tlv)) {
                    fprintf(stderr, "truncated PR-SCTP notification\n");
                    goto out;
                }
                if (notification->sn_header.sn_type == SCTP_SEND_FAILED_EVENT) {
                    struct sctp_send_failed_event *failed =
                        &notification->sn_send_failed_event;
                    size_t minimum_length =
                        offsetof(struct sctp_send_failed_event, ssfe_data) +
                        sizeof(abandoned);
                    if ((size_t)length < minimum_length ||
                        failed->ssfe_length < minimum_length ||
                        failed->ssfe_info.snd_sid != FEATURE_PR_STREAM ||
                        failed->ssfe_info.snd_ppid != htonl(test_pr_sctp_rtx ? FEATURE_PR_RTX_PPID : FEATURE_PR_TTL_PPID) ||
                        failed->ssfe_info.snd_context != FEATURE_PR_CONTEXT ||
                        (failed->ssfe_flags & SCTP_DATA_SENT) == 0 ||
                        memcmp(failed->ssfe_data, abandoned, sizeof(abandoned)) != 0) {
                        fprintf(stderr, "PR-SCTP send-failed notification did not match the abandoned message\n");
                        goto out;
                    }
                    send_failed_seen = 1;
                    fprintf(stderr, "verified SCTP_SEND_FAILED_EVENT for sent %s message\n",
                            test_pr_sctp_rtx ? "RTX" : "TTL");
                } else if (notification->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
                           (size_t)length >= sizeof(struct sctp_assoc_change) &&
                           notification->sn_assoc_change.sac_state == SCTP_COMM_UP) {
                    continue;
                } else {
                    fprintf(stderr, "unexpected PR-SCTP notification type=%u\n",
                            (unsigned int)notification->sn_header.sn_type);
                    goto out;
                }
            } else {
                uint32_t magic;
                uint16_t sequence;
                memcpy(&magic, received, 4);
                memcpy(&sequence, received + 8, 2);
                if (followup_seen || length != SIZE ||
                    !(message_flags & MSG_EOR) ||
                    info_type != SCTP_RECVV_RCVINFO ||
                    ri.rcv_sid != FEATURE_PR_STREAM ||
                    ri.rcv_ppid != htonl(FEATURE_PR_FOLLOWUP_PPID) ||
                    ri.rcv_context != CLIENT_CONTEXT ||
                    (ri.rcv_flags & SCTP_UNORDERED) != 0 ||
                    ntohl(magic) != MAGIC || received[4] != 1 ||
                    received[5] != 6 || ntohs(sequence) != FEATURE_PR_FOLLOWUP_SEQUENCE ||
                    memcmp(received + 12, "SCTPTEST", 8) != 0) {
                    fprintf(stderr, "reliable PR-SCTP successor response validation failed\n");
                    goto out;
                }
                followup_seen = 1;
            }
        }
        puts(test_pr_sctp_rtx ?
             "PASS PR-SCTP RTX: abandoned DATA reported by send-failed event; reliable successor delivered after FORWARD-TSN" :
             "PASS PR-SCTP TTL: abandoned DATA reported by send-failed event; reliable successor delivered after FORWARD-TSN");
    }

    if (test_idata && skip_idata) {
        puts("SKIP I-DATA data exchange: Linux kernel I-DATA FSN numbering differs from the RFC 8260 sequence used by usrsctp and FreeBSD; negotiation verified only.");
    } else if (test_idata) {
        int fragments = read_large_pair(s, control_fd,
                                       (struct sockaddr *)&control_peer, peerlen,
                                       large_in, association_up);
        if (fragments < 4) { fprintf(stderr, "I-DATA messages were not partially delivered\n"); goto out; }
        printf("PASS fragmentation/I-DATA: two %u-byte messages reassembled from %d partial-delivery reads\n", (unsigned int)LARGE_SIZE, fragments);
    } else {
        puts("PASS RFC 6525 isolation: association established without RFC 8260 interleaving");
    }
    if (test_auth && verify_client_auth(s) < 0) goto out;
    if (test_stream_add && test_added_stream(s) < 0) goto out;
    if (test_kernel_reset && test_kernel_stream_reset(s) < 0) goto out;
    if (test_client_reset && test_client_stream_reset(s, control_fd) < 0) goto out;
    if (usrsctp_shutdown(s, SHUT_WR) < 0) {
        perror("usrsctp_shutdown");
        goto out;
    }
    {
        uint8_t discard[sizeof(union sctp_notification)];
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
                    fprintf(stderr, "truncated notification during shutdown\n");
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
                fprintf(stderr, "unexpected notification during shutdown: type=%u\n",
                        (unsigned int)notification->sn_header.sn_type);
                goto out;
            }
            fprintf(stderr, "unexpected application data during shutdown\n");
            goto out;
        }
        if (!shutdown_complete) {
            fprintf(stderr, "missing SCTP shutdown-complete notification\n");
            goto out;
        }
    }
    puts("PASS multistream: four streams, ordered sequence, unordered messages, PPID/context and association notification verified");
    rc = 0;
out:
    if (control_fd >= 0) close(control_fd);
    for (i = 0; i < LARGE_COUNT; i++) { free(large_out[i]); free(large_in[i]); }
    if (s != NULL) {
        usrsctp_close(s);
    }
    while (usrsctp_finish() != 0) {
        sleep(1);
    }
    return rc;
}


/* -------------------------------------------------------------------------
 * RFC 5061 ADD-IP and path-failover tests
 * ------------------------------------------------------------------------- */

static int
set_peer_address_heartbeat(struct socket *s, const struct sockaddr_in *address)
{
    struct sctp_paddrparams params;

    memset(&params, 0, sizeof(params));
    memcpy(&params.spp_address, address, sizeof(*address));
    params.spp_hbinterval = 1000;
    params.spp_pathmaxrxt = 2;
    params.spp_flags = SPP_HB_ENABLE | SPP_HB_DEMAND;
    fprintf(stderr, "ADD-IP client: enabling heartbeat for peer %s:%u\n",
            inet_ntoa(address->sin_addr), (unsigned int)ntohs(address->sin_port));
    fflush(stderr);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PEER_ADDR_PARAMS,
                           &params, sizeof(params)) < 0) {
        perror("ADD-IP client SCTP_PEER_ADDR_PARAMS");
        return (-1);
    }
    fprintf(stderr, "ADD-IP client: peer heartbeat configuration completed\n");
    fflush(stderr);
    return (0);
}


static int
wait_peer_address_active(struct socket *s, const struct sockaddr_in *address)
{
    struct sctp_paddrinfo info;
    struct timespec start, now;
    socklen_t info_length;
    unsigned int attempt = 0;

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) {
        perror("ADD-IP reading peer activation start time");
        return (-1);
    }
    for (;;) {
        memset(&info, 0, sizeof(info));
        memcpy(&info.spinfo_address, address, sizeof(*address));
        info_length = sizeof(info);
        if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_GET_PEER_ADDR_INFO,
                               &info, &info_length) < 0) {
            perror("ADD-IP querying reciprocal peer path state");
            return (-1);
        }
        if (info.spinfo_state == SCTP_ACTIVE) {
            fprintf(stderr, "ADD-IP client: reciprocal peer path %s:%u is ACTIVE after %u polls\n",
                    inet_ntoa(address->sin_addr),
                    (unsigned int)ntohs(address->sin_port), attempt + 1);
            fflush(stderr);
            return (0);
        }
        if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
            perror("ADD-IP reading peer activation time");
            return (-1);
        }
        if (now.tv_sec - start.tv_sec >= 30) {
            fprintf(stderr, "ADD-IP client: reciprocal peer path activation timed out; state=%u\n",
                    (unsigned int)info.spinfo_state);
            errno = ETIMEDOUT;
            return (-1);
        }
        if ((attempt++ % 1000U) == 0) {
            fprintf(stderr, "ADD-IP client: reciprocal peer path state=%u while awaiting HEARTBEAT_ACK\n",
                    (unsigned int)info.spinfo_state);
            fflush(stderr);
        }
        sched_yield();
    }
}


static int
run_addip(const char *ip, uint16_t port, uint16_t local_udp, uint16_t remote_udp)
{
    struct sockaddr_in local, peer, added, peer_secondary;
    struct sctp_initmsg init;
    struct sctp_udpencaps enc;
    struct sctp_assoc_value asconf;
    struct sctp_event event;
    struct socket *s = NULL;
    struct sockaddr_in control_local;
    struct sockaddr_storage control_server;
    socklen_t control_server_length = sizeof(control_server);
    struct sctp_setprim primary;
    struct sctp_status status;
    const struct sockaddr_in *selected_primary;
    socklen_t status_length;
    struct timeval control_timeout = {60, 0};
    uint8_t buffer[512];
    int control_fd = -1, association_up = 0, rc = 1;

    if (port > UINT16_MAX - 1000U) return 2;
    memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET;
    peer.sin_port = htons(port);
#if defined(HAVE_SIN_LEN)
    peer.sin_len = sizeof(peer);
#endif
    if (inet_pton(AF_INET, ip, &peer.sin_addr) != 1) return 2;

    if (local_udp > UINT16_MAX - 1000U) return 2;
    control_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (control_fd < 0) { perror("ADD-IP control socket"); goto out; }
    memset(&control_local, 0, sizeof(control_local));
    control_local.sin_family = AF_INET;
    control_local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    control_local.sin_port = htons((uint16_t)(local_udp + 1000U));
#if defined(HAVE_SIN_LEN)
    control_local.sin_len = sizeof(control_local);
#endif
    if (bind(control_fd, (struct sockaddr *)&control_local, sizeof(control_local)) < 0 ||
        setsockopt(control_fd, SOL_SOCKET, SO_RCVTIMEO,
                   &control_timeout, sizeof(control_timeout)) < 0) {
        perror("ADD-IP control bind/timeout"); goto out;
    }
    usrsctp_init(local_udp, NULL, debug_printf_stack);
    s = usrsctp_socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP, NULL, NULL, 0, NULL);
    if (s == NULL) { perror("ADD-IP usrsctp_socket"); goto out; }
    memset(&init, 0, sizeof(init));
    init.sinit_num_ostreams = 4;
    init.sinit_max_instreams = 16;
    init.sinit_max_attempts = 5;
    init.sinit_max_init_timeo = 4000;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INITMSG, &init, sizeof(init)) < 0) {
        perror("ADD-IP SCTP_INITMSG"); goto out;
    }
    if (configure_client_auth(s) < 0) goto out;
    asconf.assoc_id = SCTP_FUTURE_ASSOC;
    asconf.assoc_value = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_ASCONF_SUPPORTED,
                           &asconf, sizeof(asconf)) < 0) {
        perror("SCTP_ASCONF_SUPPORTED"); goto out;
    }
    fprintf(stderr, "ADD-IP usrsctp requested ASCONF for future associations (value=%u)\\n",
            asconf.assoc_value);
    fflush(stderr);
    memset(&event, 0, sizeof(event));
    event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE;
    event.se_on = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("ADD-IP SCTP_EVENT"); goto out;
    }
    event.se_type = SCTP_SHUTDOWN_EVENT;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("ADD-IP SCTP_SHUTDOWN_EVENT"); goto out;
    }
    event.se_type = SCTP_PEER_ADDR_CHANGE;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof(event)) < 0) {
        perror("ADD-IP SCTP_PEER_ADDR_CHANGE"); goto out;
    }
    memset(&enc, 0, sizeof(enc));
    enc.sue_address.ss_family = AF_INET;
    enc.sue_port = htons(remote_udp);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                           &enc, sizeof(enc)) < 0) {
        perror("ADD-IP SCTP_REMOTE_UDP_ENCAPS_PORT"); goto out;
    }
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons((uint16_t)(port + 1000U));
#if defined(HAVE_SIN_LEN)
    local.sin_len = sizeof(local);
#endif
    if (usrsctp_bind(s, (struct sockaddr *)&local, sizeof(local)) < 0) {
        perror("ADD-IP primary bind"); goto out;
    }
    added = local;
    added.sin_addr.s_addr = htonl(0x7f000004U);
    if (usrsctp_bindx(s, (struct sockaddr *)&added, 1, SCTP_BINDX_ADD_ADDR) < 0) {
        perror("ADD-IP initial multihoming bindx 127.0.0.4");
        goto out;
    }
    fprintf(stderr, "ADD-IP client: initial local multihoming address 127.0.0.4 bound before connect\\n");
    fprintf(stderr, "ADD-IP client: starting usrsctp_connect\n");
    fflush(stderr);
    if (usrsctp_connect(s, (struct sockaddr *)&peer, sizeof(peer)) < 0) {
        perror("ADD-IP connect"); goto out;
    }
    fprintf(stderr, "ADD-IP client: usrsctp_connect returned; waiting for COMM_UP\n");
    fflush(stderr);
    while (!association_up) {
        int flags = 0;
        ssize_t length = usrsctp_recvv(s, buffer, sizeof(buffer), NULL, NULL,
                                       NULL, NULL, NULL, &flags);
        if (length < 0) { perror("ADD-IP waiting for COMM_UP"); goto out; }
        if (!(flags & MSG_NOTIFICATION) || (size_t)length < sizeof(struct sctp_tlv)) {
            fprintf(stderr, "unexpected data before ADD-IP COMM_UP\\n"); goto out;
        }
        if (((union sctp_notification *)buffer)->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
            (size_t)length >= sizeof(struct sctp_assoc_change)) {
            const struct sctp_assoc_change *change =
                &((union sctp_notification *)buffer)->sn_assoc_change;
            if (change->sac_state == SCTP_COMM_UP) association_up = 1;
            else if (change->sac_state == SCTP_COMM_LOST ||
                     change->sac_state == SCTP_CANT_STR_ASSOC) {
                fprintf(stderr, "ADD-IP association failed state=%u error=%u\\n",
                        change->sac_state, change->sac_error);
                goto out;
            }
        }
    }
    fprintf(stderr, "ADD-IP client: COMM_UP received; verifying initial multihoming\n");
    fflush(stderr);
    {
        struct sockaddr *initial_addresses = NULL;
        int initial_count, address_index, found_primary = 0, found_initial = 0;
        memset(&status, 0, sizeof(status));
        status_length = sizeof(status);
        if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                               &status, &status_length) < 0) {
            perror("ADD-IP initial multihoming SCTP_STATUS");
            goto out;
        }
        initial_count = usrsctp_getladdrs(s, status.sstat_assoc_id,
                                          &initial_addresses);
        if (initial_count < 0 || initial_addresses == NULL) {
            perror("ADD-IP initial multihoming getladdrs");
            goto out;
        }
        for (address_index = 0; address_index < initial_count; address_index++) {
            const struct sockaddr_in *address =
                (const struct sockaddr_in *)&initial_addresses[address_index];
            if (address->sin_family != AF_INET) continue;
            if (address->sin_addr.s_addr == htonl(0x7f000001U)) found_primary = 1;
            if (address->sin_addr.s_addr == htonl(0x7f000004U)) found_initial = 1;
        }
        usrsctp_freepaddrs(initial_addresses);
        if (!found_primary || !found_initial) {
            fprintf(stderr, "initial multihoming verification failed: primary=%d initial_127.0.0.4=%d\\n",
                    found_primary, found_initial);
            goto out;
        }
        puts("PASS usrsctp RFC 5061 initial multihoming: INIT included local addresses 127.0.0.1 and 127.0.0.4");
        fflush(stdout);
    }
    fprintf(stderr, "ADD-IP client: adding dynamic local address 127.0.0.2\n");
    fflush(stderr);
    added = local;
    added.sin_addr.s_addr = htonl(0x7f000002U);
    if (usrsctp_bindx(s, (struct sockaddr *)&added, 1, SCTP_BINDX_ADD_ADDR) < 0) {
        perror("usrsctp_bindx ADD-IP"); goto out;
    }
    fprintf(stderr, "ADD-IP client: local bindx completed for 127.0.0.2; checking negotiated ASCONF support\\n");
    fflush(stderr);
    memset(&status, 0, sizeof(status));
    status_length = sizeof(status);
    if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                           &status, &status_length) == 0) {
        fprintf(stderr, "ADD-IP client association status: state=%u assoc_id=%u\\n",
                (unsigned int)status.sstat_state, (unsigned int)status.sstat_assoc_id);
        fflush(stderr);
        asconf.assoc_id = status.sstat_assoc_id;
        asconf.assoc_value = 0;
        {
            socklen_t asconf_length = sizeof(asconf);
            if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_ASCONF_SUPPORTED,
                                   &asconf, &asconf_length) < 0) {
                perror("ADD-IP client SCTP_ASCONF_SUPPORTED query");
                goto out;
            }
        }
        fprintf(stderr, "ADD-IP client: negotiated ASCONF support=%u\\n",
                asconf.assoc_value);
        fflush(stderr);
        {
            const sctp_assoc_t address_query_ids[2] = {
                SCTP_FUTURE_ASSOC, status.sstat_assoc_id
            };
            const char *address_query_labels[2] = {
                "endpoint", "association"
            };
            unsigned int query_index;
            for (query_index = 0; query_index < 2; query_index++) {
                struct sockaddr *local_addresses = NULL;
                int local_address_count = usrsctp_getladdrs(
                    s, address_query_ids[query_index], &local_addresses);
                int address_index;
                if (local_address_count < 0) {
                    fprintf(stderr, "ADD-IP client: %s local-address query failed: %s\\n",
                            address_query_labels[query_index], strerror(errno));
                    continue;
                }
                fprintf(stderr, "ADD-IP client: %s local-address count=%d\\n",
                        address_query_labels[query_index], local_address_count);
                for (address_index = 0; address_index < local_address_count;
                     address_index++) {
                    struct sockaddr_in *address =
                        &((struct sockaddr_in *)local_addresses)[address_index];
                    char address_text[INET_ADDRSTRLEN];
                    if (address->sin_family != AF_INET) continue;
                    if (inet_ntop(AF_INET, &address->sin_addr,
                                  address_text, sizeof(address_text)) == NULL) {
                        (void)snprintf(address_text, sizeof(address_text), "(invalid)");
                    }
                    fprintf(stderr, "ADD-IP client: %s local address[%d]=%s\\n",
                            address_query_labels[query_index], address_index,
                            address_text);
                }
                usrsctp_freeladdrs(local_addresses);
                fflush(stderr);
            }
        }
    } else {
        perror("ADD-IP client SCTP_STATUS");
        goto out;
    }
    fflush(stderr);
    /*
     * The native kernel peer's SCTP_PEER_ADDR_CHANGE notification is the
     * authoritative confirmation that the address was accepted. The
     * association-scoped usrsctp_getladdrs result does not include this
     * dynamically added address on the current one-to-one socket API path.
     */
    fprintf(stderr, "ADD-IP client: waiting for kernel ADDIP-OK control datagram\n");
    fflush(stderr);
    {
        ssize_t length = recvfrom(control_fd, buffer, sizeof(buffer), 0,
                                  (struct sockaddr *)&control_server,
                                  &control_server_length);
        if (length != 8 || memcmp(buffer, "ADDIP-OK", 8) != 0) {
            if (length < 0) perror("ADD-IP waiting for kernel control confirmation");
            else fprintf(stderr, "invalid ADD-IP control confirmation length=%ld\\n", (long)length);
            goto out;
        }
    }
    fprintf(stderr, "ADD-IP client: received ADDIP-OK; waiting for reciprocal peer-address notification\n");
    fflush(stderr);
    {
        int reciprocal_address_added = 0;
        while (!reciprocal_address_added) {
            int flags = 0;
            ssize_t length = usrsctp_recvv(s, buffer, sizeof(buffer), NULL, NULL,
                                           NULL, NULL, NULL, &flags);
            if (length < 0) {
                perror("ADD-IP waiting for reciprocal peer address notification");
                goto out;
            }
            if (!(flags & MSG_NOTIFICATION) ||
                (size_t)length < sizeof(struct sctp_tlv)) {
                fprintf(stderr, "unexpected data while waiting for reciprocal ADD-IP notification\\n");
                goto out;
            }
            if (((union sctp_notification *)buffer)->sn_header.sn_type ==
                    SCTP_PEER_ADDR_CHANGE &&
                (size_t)length >= sizeof(struct sctp_paddr_change)) {
                const struct sctp_paddr_change *change =
                    &((union sctp_notification *)buffer)->sn_paddr_change;
                if (change->spc_state == SCTP_ADDR_ADDED &&
                    change->spc_aaddr.ss_family == AF_INET) {
                    const struct sockaddr_in *address =
                        (const struct sockaddr_in *)&change->spc_aaddr;
                    if (address->sin_addr.s_addr == htonl(0x7f000003U)) {
                        reciprocal_address_added = 1;
                    }
                }
            }
        }
    }
    fprintf(stderr, "ADD-IP client: reciprocal address 127.0.0.3 notification received\n");
    fflush(stderr);
    fprintf(stderr, "ADD-IP client: configuring heartbeat for reciprocal peer path\n");
    fflush(stderr);
    memset(&peer_secondary, 0, sizeof(peer_secondary));
    peer_secondary.sin_family = AF_INET;
    peer_secondary.sin_port = htons(port);
    peer_secondary.sin_addr.s_addr = htonl(0x7f000003U);
#if defined(HAVE_SIN_LEN)
    peer_secondary.sin_len = sizeof(peer_secondary);
#endif
    if (set_peer_address_heartbeat(s, &peer_secondary) < 0) {
        perror("usrsctp enable heartbeat for peer address 127.0.0.3");
        goto out;
    }
    fprintf(stderr, "ADD-IP client: reciprocal peer address added; heartbeat enabled\n");
    fflush(stderr);
    puts("PASS usrsctp RFC 5061 ADD-IP: native kernel peer added 127.0.0.3 and usrsctp received SCTP_ADDR_ADDED");
    /*
     * SPP_HB_DEMAND requests immediate validation. Poll the association's
     * peer-address state directly and select the path only after HEARTBEAT_ACK
     * has made it ACTIVE. This avoids an unrelated native-kernel delay/control
     * handshake and never calls SCTP_PRIMARY_ADDR on an unconfirmed path.
     */
    if (wait_peer_address_active(s, &peer_secondary) < 0) {
        perror("ADD-IP waiting for reciprocal peer path ACTIVE");
        goto out;
    }
    memset(&primary, 0, sizeof(primary));
    memcpy(&primary.ssp_addr, &peer_secondary, sizeof(peer_secondary));
    primary.ssp_assoc_id = 0;
    fprintf(stderr, "ADD-IP client: selecting confirmed reciprocal peer 127.0.0.3 as primary\n");
    fflush(stderr);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PRIMARY_ADDR,
                           &primary, sizeof(primary)) < 0) {
        perror("usrsctp SCTP_PRIMARY_ADDR for reciprocal peer 127.0.0.3");
        goto out;
    }
    fprintf(stderr, "ADD-IP client: reciprocal primary selection completed\n");
    fflush(stderr);
    {
        struct timespec start, now;
        unsigned int attempt = 0;
        if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) {
            perror("ADD-IP reading primary activation start time");
            goto out;
        }
        for (;;) {
            memset(&status, 0, sizeof(status));
            status_length = sizeof(status);
            if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                                   &status, &status_length) < 0) {
                perror("usrsctp SCTP_STATUS after reciprocal primary selection");
                goto out;
            }
            if (status.sstat_primary.spinfo_address.ss_family == AF_INET) {
                selected_primary = (const struct sockaddr_in *)&status.sstat_primary.spinfo_address;
                if (selected_primary->sin_addr.s_addr == peer_secondary.sin_addr.s_addr &&
                    selected_primary->sin_port == peer_secondary.sin_port &&
                    status.sstat_primary.spinfo_state == SCTP_ACTIVE) {
                    break;
                }
            }
            if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
                perror("ADD-IP reading primary activation time");
                goto out;
            }
            if (now.tv_sec - start.tv_sec >= 30) {
                fprintf(stderr, "usrsctp SCTP_PRIMARY_ADDR did not reach active peer 127.0.0.3; state=%u\n",
                        (unsigned int)status.sstat_primary.spinfo_state);
                errno = ETIMEDOUT;
                goto out;
            }
            if ((attempt++ % 1000U) == 0) {
                fprintf(stderr, "ADD-IP client: selected reciprocal primary state=%u while awaiting activation\n",
                        (unsigned int)status.sstat_primary.spinfo_state);
                fflush(stderr);
            }
            sched_yield();
        }
    }
    puts("PASS usrsctp SCTP_PRIMARY_ADDR: selected active reciprocal peer path 127.0.0.3");
    if (set_peer_address_heartbeat(s, &peer) < 0) {
        perror("usrsctp configure primary peer path failure detection");
        goto out;
    }
    puts("Configured usrsctp primary peer path heartbeat=1000ms pathmaxrxt=2");
    /*
     * Restore the original 127.0.0.1 path on both endpoints. The harness
     * will suppress only this path, leaving reciprocal 127.0.0.3 available.
     */
    memset(&primary, 0, sizeof(primary));
    memcpy(&primary.ssp_addr, &peer, sizeof(peer));
    primary.ssp_assoc_id = 0;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PRIMARY_ADDR,
                           &primary, sizeof(primary)) < 0) {
        perror("usrsctp restore original primary peer path 127.0.0.1");
        goto out;
    }
    memset(&status, 0, sizeof(status));
    status_length = sizeof(status);
    if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                           &status, &status_length) < 0 ||
        status.sstat_primary.spinfo_address.ss_family != AF_INET ||
        ((const struct sockaddr_in *)&status.sstat_primary.spinfo_address)->sin_addr.s_addr !=
            peer.sin_addr.s_addr ||
        status.sstat_primary.spinfo_state != SCTP_ACTIVE) {
        perror("usrsctp verify restored original primary peer path");
        goto out;
    }
    puts("PASS usrsctp SCTP_PRIMARY_ADDR: restored original primary peer path 127.0.0.1 before impairment");
    fflush(stdout);
    fprintf(stderr, "ADD-IP client: sending FAILOVER-READY control message\n");
    fflush(stderr);
    if (sendto(control_fd, "FAILOVER-READY", sizeof("FAILOVER-READY") - 1, 0,
               (struct sockaddr *)&control_server, control_server_length) !=
        (ssize_t)(sizeof("FAILOVER-READY") - 1)) {
        perror("ADD-IP failover readiness notification");
        goto out;
    }
    {
        static const char go[] = "FAILOVER-GO";
        ssize_t length;
        fprintf(stderr, "ADD-IP client: waiting for impairment harness GO message\n");
        fflush(stderr);
        length = recv(control_fd, buffer, sizeof(buffer), 0);
        if (length != (ssize_t)(sizeof(go) - 1) ||
            memcmp(buffer, go, sizeof(go) - 1) != 0) {
            if (length < 0) perror("ADD-IP waiting for failover impairment");
            else fprintf(stderr, "invalid ADD-IP failover go message\n");
            goto out;
        }
        fprintf(stderr, "ADD-IP client: received impairment harness GO message\n");
        fflush(stderr);
    }
    {
        static const char request[] = "usrsctp-kernel-addip-failover-check-v1";
        struct sctp_sndinfo send_info;
        ssize_t length;

        memset(&send_info, 0, sizeof(send_info));
        send_info.snd_sid = 0;
        send_info.snd_ppid = htonl(0x41444631U);
        fprintf(stderr, "ADD-IP client: sending tagged SCTP failover payload on alternate path\n");
        fflush(stderr);
        if (usrsctp_sendv(s, request, sizeof(request) - 1, NULL, 0,
                          &send_info, sizeof(send_info), SCTP_SENDV_SNDINFO, 0) !=
            (ssize_t)(sizeof(request) - 1)) {
            perror("usrsctp sending ADD-IP failover payload");
            goto out;
        }
        fprintf(stderr, "ADD-IP client: tagged SCTP failover payload accepted by usrsctp_sendv\n");
        fflush(stderr);
        {
            static const char received[] = "FAILOVER-RECEIVED";
            struct timeval path_poll_timeout = {1, 0};
            unsigned int poll_attempt;
            int acknowledgement_received = 0;
            if (setsockopt(control_fd, SOL_SOCKET, SO_RCVTIMEO,
                           &path_poll_timeout, sizeof(path_poll_timeout)) < 0) {
                perror("ADD-IP set failover acknowledgement poll timeout");
                goto out;
            }
            for (poll_attempt = 0; poll_attempt < 30; poll_attempt++) {
                length = recvfrom(control_fd, buffer, sizeof(buffer), 0, NULL, NULL);
                if (length >= 0) {
                    if (length != (ssize_t)(sizeof(received) - 1) ||
                        memcmp(buffer, received, sizeof(received) - 1) != 0) {
                        fprintf(stderr, "invalid kernel failover receive acknowledgement\n");
                        goto out;
                    }
                    acknowledgement_received = 1;
                    break;
                }
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    perror("usrsctp waiting for kernel failover receive acknowledgement");
                    goto out;
                }
                if (errno == EINTR) continue;
                memset(&status, 0, sizeof(status));
                status_length = sizeof(status);
                if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                                       &status, &status_length) < 0) {
                    perror("ADD-IP query association while awaiting kernel acknowledgement");
                    goto out;
                }
                {
                    struct sctp_paddrinfo primary_info, alternate_info;
                    socklen_t info_length = sizeof(primary_info);
                    int primary_ok, alternate_ok;
                    int primary_error = 0, alternate_error = 0;
                    memset(&primary_info, 0, sizeof(primary_info));
                    memcpy(&primary_info.spinfo_address, &peer, sizeof(peer));
                    primary_ok = usrsctp_getsockopt(
                        s, IPPROTO_SCTP, SCTP_GET_PEER_ADDR_INFO,
                        &primary_info, &info_length);
                    if (primary_ok < 0) primary_error = errno;
                    memset(&alternate_info, 0, sizeof(alternate_info));
                    memcpy(&alternate_info.spinfo_address, &peer_secondary,
                           sizeof(peer_secondary));
                    info_length = sizeof(alternate_info);
                    alternate_ok = usrsctp_getsockopt(
                        s, IPPROTO_SCTP, SCTP_GET_PEER_ADDR_INFO,
                        &alternate_info, &info_length);
                    if (alternate_ok < 0) alternate_error = errno;
                    fprintf(stderr,
                            "ADD-IP client: awaiting kernel ACK attempt=%u association_state=%u primary_result=%d primary_state=%u primary_errno=%d alternate_result=%d alternate_state=%u alternate_errno=%d\n",
                            poll_attempt + 1, (unsigned int)status.sstat_state,
                            primary_ok, (unsigned int)primary_info.spinfo_state, primary_error,
                            alternate_ok, (unsigned int)alternate_info.spinfo_state, alternate_error);
                    fflush(stderr);
                }
            }
            if (!acknowledgement_received) {
                fprintf(stderr, "ADD-IP client: kernel did not acknowledge tagged payload within 30 seconds\n");
                goto out;
            }
        }
        puts("PASS kernel acknowledged receipt of tagged SCTP data sent during primary-path impairment");
        fflush(stdout);
        {
            struct sctp_paddrinfo primary_info, alternate_info;
            socklen_t info_length;
            unsigned int attempt;
            int failover_confirmed = 0;

            /*
             * The data echo can arrive before the retransmission/heartbeat
             * machinery has marked the impaired path inactive. Wait for the
             * bounded path-state transition instead of sampling it once.
             */
            for (attempt = 0; attempt < 30; attempt++) {
                memset(&status, 0, sizeof(status));
                status_length = sizeof(status);
                if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_STATUS,
                                       &status, &status_length) < 0) {
                    perror("usrsctp query association state during ADD-IP failover");
                    goto out;
                }
                if (status.sstat_state != SCTP_ESTABLISHED) {
                    fprintf(stderr, "usrsctp association left ESTABLISHED during ADD-IP failover: state=%u\n",
                            (unsigned int)status.sstat_state);
                    goto out;
                }
                memset(&primary_info, 0, sizeof(primary_info));
                memcpy(&primary_info.spinfo_address, &peer, sizeof(peer));
                info_length = sizeof(primary_info);
                if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_GET_PEER_ADDR_INFO,
                                       &primary_info, &info_length) < 0) {
                    perror("usrsctp query failed primary peer path");
                    goto out;
                }
                memset(&alternate_info, 0, sizeof(alternate_info));
                memcpy(&alternate_info.spinfo_address, &peer_secondary,
                       sizeof(peer_secondary));
                info_length = sizeof(alternate_info);
                if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_GET_PEER_ADDR_INFO,
                                       &alternate_info, &info_length) < 0) {
                    perror("usrsctp query alternate peer path");
                    goto out;
                }
                if (primary_info.spinfo_state == SCTP_INACTIVE &&
                    alternate_info.spinfo_state == SCTP_ACTIVE) {
                    failover_confirmed = 1;
                    break;
                }
                sleep(1);
            }
            if (!failover_confirmed) {
                fprintf(stderr, "usrsctp path states after failover timeout: primary=%u alternate=%u\n",
                        (unsigned int)primary_info.spinfo_state,
                        (unsigned int)alternate_info.spinfo_state);
                goto out;
            }
        }
        puts("PASS usrsctp ADD-IP failover: kernel confirmed tagged data; primary peer inactive, alternate 127.0.0.3 active, association established");
        fflush(stdout);
    }
    {
        struct timeval cleanup_timeout = {60, 0};
        if (setsockopt(control_fd, SOL_SOCKET, SO_RCVTIMEO,
                       &cleanup_timeout, sizeof(cleanup_timeout)) < 0) {
            perror("ADD-IP set cleanup release timeout");
            goto out;
        }
    }
    if (sendto(control_fd, "FAILOVER-DONE", sizeof("FAILOVER-DONE") - 1, 0,
               (struct sockaddr *)&control_server, control_server_length) !=
        (ssize_t)(sizeof("FAILOVER-DONE") - 1)) {
        perror("ADD-IP failover completion notification");
        goto out;
    }
    {
        static const char release[] = "FAILOVER-RELEASE";
        ssize_t length;
        fprintf(stderr, "ADD-IP client: waiting for firewall cleanup release\n");
        fflush(stderr);
        length = recv(control_fd, buffer, sizeof(buffer), 0);
        if (length != (ssize_t)(sizeof(release) - 1) ||
            memcmp(buffer, release, sizeof(release) - 1) != 0) {
            if (length < 0) perror("ADD-IP waiting for impairment cleanup");
            else fprintf(stderr, "invalid ADD-IP failover release message\n");
            goto out;
        }
    }
    puts("PASS usrsctp ADD-IP failover: primary-path impairment removed after successful alternate-path exchange");
    fflush(stdout);
    {
        static const char request[] = "REMOVE-CLIENT-ADDRESS";
        static const char response[] = "CLIENT-ADDRESS-REMOVED";
        ssize_t length;
        struct sockaddr *local_addresses = NULL;
        int local_count, address_index, found_original = 0, found_removed = 0;
        fprintf(stderr, "ADD-IP client: waiting for explicit address-removal request\\n");
        length = recv(control_fd, buffer, sizeof(buffer), 0);
        if (length != (ssize_t)(sizeof(request) - 1) ||
            memcmp(buffer, request, sizeof(request) - 1) != 0) {
            if (length < 0) perror("ADD-IP waiting for address-removal request");
            else fprintf(stderr, "invalid ADD-IP address-removal request\\n");
            goto out;
        }
        added = local;
        added.sin_addr.s_addr = htonl(0x7f000002U);
        if (usrsctp_bindx(s, (struct sockaddr *)&added, 1,
                          SCTP_BINDX_REM_ADDR) < 0) {
            perror("usrsctp_bindx REMOVE_ADDR 127.0.0.2");
            goto out;
        }
        if (sendto(control_fd, response, sizeof(response) - 1, 0,
                   (struct sockaddr *)&control_server, control_server_length) !=
            (ssize_t)(sizeof(response) - 1)) {
            perror("ADD-IP client address-removal acknowledgement");
            goto out;
        }
        {
            static const char removal_ack[] = "CLIENT-ADDRESS-REMOVED-ACK";
            length = recv(control_fd, buffer, sizeof(buffer), 0);
            if (length != (ssize_t)(sizeof(removal_ack) - 1) ||
                memcmp(buffer, removal_ack, sizeof(removal_ack) - 1) != 0) {
                if (length < 0) perror("ADD-IP waiting for kernel local-address removal acknowledgement");
                else fprintf(stderr, "invalid kernel local-address removal acknowledgement\\n");
                goto out;
            }
        }
        for (;;) {
            int flags = 0;
            ssize_t notification_length = usrsctp_recvv(
                s, buffer, sizeof(buffer), NULL, NULL, NULL, NULL, NULL, &flags);
            if (notification_length < 0) {
                perror("ADD-IP waiting for peer-address removal notification");
                goto out;
            }
            if (!(flags & MSG_NOTIFICATION) ||
                (size_t)notification_length < sizeof(struct sctp_tlv)) {
                fprintf(stderr, "unexpected SCTP data during ADD-IP address removal\\n");
                goto out;
            }
            if (((union sctp_notification *)buffer)->sn_header.sn_type ==
                SCTP_PEER_ADDR_CHANGE &&
                (size_t)notification_length >= sizeof(struct sctp_paddr_change)) {
                const struct sctp_paddr_change *change =
                    &((union sctp_notification *)buffer)->sn_paddr_change;
                if (change->spc_aaddr.ss_family == AF_INET &&
                    ((const struct sockaddr_in *)&change->spc_aaddr)->sin_addr.s_addr ==
                        htonl(0x7f000003U) &&
                    change->spc_state == SCTP_ADDR_REMOVED) {
                    break;
                }
            }
            if (((union sctp_notification *)buffer)->sn_header.sn_type ==
                SCTP_ASSOC_CHANGE &&
                (size_t)notification_length >= sizeof(struct sctp_assoc_change) &&
                ((union sctp_notification *)buffer)->sn_assoc_change.sac_state ==
                    SCTP_COMM_LOST) {
                fprintf(stderr, "association lost during ADD-IP address removal\\n");
                goto out;
            }
        }
        local_count = usrsctp_getladdrs(s, status.sstat_assoc_id, &local_addresses);
        if (local_count < 0 || local_addresses == NULL) {
            perror("ADD-IP query local addresses after removal");
            goto out;
        }
        for (address_index = 0; address_index < local_count; address_index++) {
            const struct sockaddr_in *address =
                (const struct sockaddr_in *)&local_addresses[address_index];
            if (address->sin_family != AF_INET) continue;
            if (address->sin_addr.s_addr == htonl(0x7f000001U)) found_original = 1;
            if (address->sin_addr.s_addr == htonl(0x7f000002U)) found_removed = 1;
        }
        usrsctp_freepaddrs(local_addresses);
        if (!found_original || found_removed) {
            fprintf(stderr, "ADD-IP local address removal verification failed: original=%d removed_address_still_present=%d\\n",
                    found_original, found_removed);
            goto out;
        }
        if (sendto(control_fd, "PEER-ADDRESS-REMOVED",
                   sizeof("PEER-ADDRESS-REMOVED") - 1, 0,
                   (struct sockaddr *)&control_server, control_server_length) !=
            (ssize_t)(sizeof("PEER-ADDRESS-REMOVED") - 1)) {
            perror("ADD-IP peer-address removal acknowledgement");
            goto out;
        }
        puts("PASS usrsctp RFC 5061 address removal: local 127.0.0.2 removed and kernel peer 127.0.0.3 removal notified");
        fflush(stdout);
    }
    if (usrsctp_shutdown(s, SHUT_WR) < 0) {
        perror("ADD-IP graceful shutdown");
        goto out;
    }
    for (;;) {
        int flags = 0;
        ssize_t length = usrsctp_recvv(s, buffer, sizeof(buffer), NULL, NULL,
                                       NULL, NULL, NULL, &flags);
        if (length < 0) {
            perror("ADD-IP waiting for shutdown completion");
            goto out;
        }
        if (length == 0) break;
        if (flags & MSG_NOTIFICATION) {
            union sctp_notification *notification = (union sctp_notification *)buffer;
            if (notification->sn_header.sn_type == SCTP_SHUTDOWN_EVENT ||
                (notification->sn_header.sn_type == SCTP_ASSOC_CHANGE &&
                 (size_t)length >= sizeof(struct sctp_assoc_change) &&
                 notification->sn_assoc_change.sac_state == SCTP_SHUTDOWN_COMP)) {
                break;
            }
        }
    }
    rc = 0;
out:
    if (control_fd >= 0) close(control_fd);
    if (s != NULL) {
        usrsctp_close(s);
    }
    while (usrsctp_finish() != 0) sleep(1);
    return rc;
}


/* -------------------------------------------------------------------------
 * One-to-many socket and multi-association tests
 * ------------------------------------------------------------------------- */

static int
run_one_to_many(uint16_t port, uint16_t local_udp, uint16_t remote_udp)
{
    struct socket *s = NULL;
    struct sctp_initmsg init;
    struct sctp_udpencaps enc;
    struct sctp_event event;
    struct sctp_assoc_value context;
    struct sockaddr_in peers[2];
    sctp_assoc_t assoc_ids[2] = {0, 0};
    sctp_assoc_t stream_assoc_ids[2] = {0, 0};
    int assoc_up[2] = {0, 0};
    int data_seen[2] = {0, 0};
    unsigned int assoc_up_count = 0;
    unsigned int data_count = 0;
    unsigned int i;
    int rc = 1;

    memset(peers, 0, sizeof(peers));
    for (i = 0; i < 2; i++) {
#if defined(HAVE_SIN_LEN)
        peers[i].sin_len = sizeof(peers[i]);
#endif
        peers[i].sin_family = AF_INET;
        peers[i].sin_port = htons((uint16_t)(port + i));
        peers[i].sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    }

    usrsctp_init(local_udp, NULL, debug_printf_stack);
    usrsctp_sysctl_set_sctp_blackhole(2);
    usrsctp_sysctl_set_sctp_no_csum_on_loopback(0);
    s = usrsctp_socket(AF_INET, SOCK_SEQPACKET, IPPROTO_SCTP,
                       NULL, NULL, 0, NULL);
    if (s == NULL) {
        perror("usrsctp one-to-many socket");
        goto out;
    }

    memset(&init, 0, sizeof(init));
    init.sinit_num_ostreams = 4;
    init.sinit_max_instreams = 16;
    init.sinit_max_attempts = 5;
    init.sinit_max_init_timeo = 4000;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_INITMSG,
                           &init, sizeof(init)) < 0) {
        perror("one-to-many SCTP_INITMSG");
        goto out;
    }

    context.assoc_id = SCTP_FUTURE_ASSOC;
    context.assoc_value = CLIENT_CONTEXT;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_CONTEXT,
                           &context, sizeof(context)) < 0) {
        perror("one-to-many SCTP_CONTEXT");
        goto out;
    }
    {
        int on = 1;
        if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_RECVRCVINFO,
                               &on, sizeof(on)) < 0) {
            perror("one-to-many SCTP_RECVRCVINFO");
            goto out;
        }
    }
    memset(&event, 0, sizeof(event));
    event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE;
    event.se_on = 1;
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT,
                           &event, sizeof(event)) < 0) {
        perror("one-to-many SCTP_EVENT");
        goto out;
    }
    memset(&enc, 0, sizeof(enc));
    enc.sue_address.ss_family = AF_INET;
    enc.sue_port = htons(remote_udp);
    if (usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_REMOTE_UDP_ENCAPS_PORT,
                           &enc, sizeof(enc)) < 0) {
        perror("one-to-many SCTP_REMOTE_UDP_ENCAPS_PORT");
        goto out;
    }

    for (i = 0; i < 2; i++) {
        uint8_t message[SIZE];
        struct sctp_sndinfo si;

        make_message(message, 1, (uint16_t)i, (uint16_t)(800U + i), 0);
        memset(&si, 0, sizeof(si));
        si.snd_sid = (uint16_t)i;
        si.snd_ppid = htonl(MAGIC);
        si.snd_context = CLIENT_CONTEXT + i;
        if (usrsctp_sendv(s, message, sizeof(message),
                          (struct sockaddr *)&peers[i], 1,
                          &si, sizeof(si), SCTP_SENDV_SNDINFO, 0) != SIZE) {
            perror("usrsctp_sendv one-to-many association message");
            goto out;
        }
        fprintf(stderr, "queued one-to-many message for peer 127.0.0.%u\n",
                i + 1U);
    }

    while (assoc_up_count < 2 || data_count < 2) {
        uint8_t received[256];
        struct sctp_rcvinfo ri;
        socklen_t info_length = sizeof(ri);
        unsigned int info_type = SCTP_RECVV_RCVINFO;
        int message_flags = 0;
        ssize_t length;

        memset(&ri, 0, sizeof(ri));
        length = usrsctp_recvv(s, received, sizeof(received), NULL, NULL,
                               &ri, &info_length, &info_type, &message_flags);
        if (length < 0) {
            perror("usrsctp_recvv one-to-many");
            goto out;
        }
        if (message_flags & MSG_NOTIFICATION) {
            union sctp_notification *notification;
            if ((size_t)length < sizeof(struct sctp_tlv)) {
                fprintf(stderr, "truncated one-to-many notification\n");
                goto out;
            }
            notification = (union sctp_notification *)received;
            if (notification->sn_header.sn_type != SCTP_ASSOC_CHANGE ||
                (size_t)length < sizeof(struct sctp_assoc_change) ||
                notification->sn_assoc_change.sac_state != SCTP_COMM_UP ||
                notification->sn_assoc_change.sac_assoc_id == 0) {
                fprintf(stderr, "unexpected one-to-many association notification type=%u state=%u error=%u assoc=%u\n",
                        (unsigned int)notification->sn_header.sn_type,
                        notification->sn_header.sn_type == SCTP_ASSOC_CHANGE ?
                        (unsigned int)notification->sn_assoc_change.sac_state : 0U,
                        notification->sn_header.sn_type == SCTP_ASSOC_CHANGE ?
                        (unsigned int)notification->sn_assoc_change.sac_error : 0U,
                        notification->sn_header.sn_type == SCTP_ASSOC_CHANGE ?
                        (unsigned int)notification->sn_assoc_change.sac_assoc_id : 0U);
                goto out;
            }
            for (i = 0; i < 2; i++) {
                if (assoc_up[i] && assoc_ids[i] ==
                    notification->sn_assoc_change.sac_assoc_id) {
                    fprintf(stderr, "duplicate one-to-many COMM_UP association ID\n");
                    goto out;
                }
            }
            if (assoc_up_count >= 2) {
                fprintf(stderr, "unexpected third one-to-many association\n");
                goto out;
            }
            assoc_ids[assoc_up_count] =
                notification->sn_assoc_change.sac_assoc_id;
            assoc_up[assoc_up_count] = 1;
            assoc_up_count++;
            fprintf(stderr, "one-to-many COMM_UP association=%u\n",
                    (unsigned int)notification->sn_assoc_change.sac_assoc_id);
            continue;
        }
        if (length != SIZE || !(message_flags & MSG_EOR) ||
            info_type != SCTP_RECVV_RCVINFO || ri.rcv_assoc_id == 0) {
            fprintf(stderr, "invalid one-to-many data receive length=%ld flags=0x%x info=%u assoc=%u\n",
                    (long)length, message_flags, info_type,
                    (unsigned int)ri.rcv_assoc_id);
            goto out;
        }
        {
            uint32_t magic;
            uint16_t stream, sequence;
            int index;
            int association_known = 0;
            memcpy(&magic, received, 4);
            memcpy(&stream, received + 6, 2);
            memcpy(&sequence, received + 8, 2);
            index = (int)ntohs(stream);
            for (i = 0; i < 2; i++) {
                if (assoc_ids[i] == ri.rcv_assoc_id) association_known = 1;
            }
            if (!association_known || index < 0 || index >= 2 ||
                data_seen[index] ||
                ntohl(magic) != MAGIC || received[4] != 1 ||
                received[5] != 2 ||
                ntohs(sequence) != (uint16_t)(800U + (unsigned int)index) ||
                ri.rcv_sid != (uint16_t)index ||
                ri.rcv_ppid != htonl(MAGIC) ||
                ri.rcv_context != CLIENT_CONTEXT ||
                memcmp(received + HEADER, "SCTPTEST", 8) != 0) {
                fprintf(stderr, "one-to-many response association/metadata mismatch\n");
                goto out;
            }
            stream_assoc_ids[index] = ri.rcv_assoc_id;
            data_seen[index] = 1;
            data_count++;
            fprintf(stderr, "one-to-many response routed to association=%u stream=%u\n",
                    (unsigned int)ri.rcv_assoc_id, (unsigned int)ri.rcv_sid);
        }
    }

    {
        uint32_t association_count = 0;
        socklen_t option_length = sizeof(association_count);
        union {
            uint32_t alignment;
            uint8_t bytes[sizeof(uint32_t) + 2U * sizeof(sctp_assoc_t)];
        } ids_storage;
        struct sctp_assoc_ids *ids =
            (struct sctp_assoc_ids *)ids_storage.bytes;
        memset(&ids_storage, 0, sizeof(ids_storage));
        if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_GET_ASSOC_NUMBER,
                               &association_count, &option_length) < 0 ||
            association_count != 2) {
            fprintf(stderr, "SCTP_GET_ASSOC_NUMBER did not report two associations (count=%u)\n",
                    association_count);
            goto out;
        }
        option_length = sizeof(ids_storage.bytes);
        if (usrsctp_getsockopt(s, IPPROTO_SCTP, SCTP_GET_ASSOC_ID_LIST,
                               ids, &option_length) < 0 ||
            ids->gaids_number_of_ids != 2) {
            perror("SCTP_GET_ASSOC_ID_LIST");
            goto out;
        }
        for (i = 0; i < 2; i++) {
            if (ids->gaids_assoc_id[i] != assoc_ids[0] &&
                ids->gaids_assoc_id[i] != assoc_ids[1]) {
                fprintf(stderr, "association ID list contains an unknown association\n");
                goto out;
            }
        }
    }
    /*
     * Keep both associations alive until the peer has independently received
     * the association-ID list and count. The native peer exits only after it
     * receives one acknowledgement on each association.
     */
    for (i = 0; i < 2; i++) {
        uint8_t acknowledgement[SIZE];
        struct sctp_sndinfo si;
        make_message(acknowledgement, 3, (uint16_t)i,
                     (uint16_t)(900U + i), 0);
        memset(&si, 0, sizeof(si));
        si.snd_sid = (uint16_t)i;
        si.snd_ppid = htonl(MAGIC);
        si.snd_context = CLIENT_CONTEXT + i;
        si.snd_assoc_id = stream_assoc_ids[i];
        if (usrsctp_sendv(s, acknowledgement, sizeof(acknowledgement),
                          NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) != SIZE) {
            perror("usrsctp_sendv one-to-many association acknowledgement");
            goto out;
        }
    }
    {
        uint8_t empty = 0;
        struct sctp_sndinfo si;
        memset(&si, 0, sizeof(si));
        si.snd_assoc_id = stream_assoc_ids[0];
        si.snd_flags = SCTP_EOF;
        if (usrsctp_sendv(s, &empty, 0, NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) < 0) {
            perror("usrsctp_sendv one-to-many graceful shutdown");
            goto out;
        }
        memset(&si, 0, sizeof(si));
        si.snd_assoc_id = stream_assoc_ids[1];
        si.snd_flags = SCTP_ABORT;
        if (usrsctp_sendv(s, &empty, 0, NULL, 0, &si, sizeof(si),
                          SCTP_SENDV_SNDINFO, 0) < 0) {
            perror("usrsctp_sendv one-to-many abort");
            goto out;
        }
    }
    {
        int graceful_complete = 0;
        int abort_complete = 0;
        while (!graceful_complete || !abort_complete) {
            uint8_t notification_data[256];
            struct sctp_rcvinfo ri;
            socklen_t info_length = sizeof(ri);
            unsigned int info_type = SCTP_RECVV_RCVINFO;
            int message_flags = 0;
            ssize_t length;
            length = usrsctp_recvv(s, notification_data,
                                   sizeof(notification_data), NULL, NULL,
                                   &ri, &info_length, &info_type, &message_flags);
            if (length < 0) {
                perror("usrsctp_recvv one-to-many lifecycle");
                goto out;
            }
            if (!(message_flags & MSG_NOTIFICATION) ||
                (size_t)length < sizeof(struct sctp_assoc_change)) {
                fprintf(stderr, "unexpected one-to-many lifecycle data/notification\n");
                goto out;
            }
            {
                union sctp_notification *notification =
                    (union sctp_notification *)notification_data;
                if (notification->sn_header.sn_type != SCTP_ASSOC_CHANGE) {
                    fprintf(stderr, "unexpected one-to-many lifecycle notification type=%u\n",
                            (unsigned int)notification->sn_header.sn_type);
                    goto out;
                }
                if (notification->sn_assoc_change.sac_assoc_id ==
                    stream_assoc_ids[0] &&
                    notification->sn_assoc_change.sac_state == SCTP_SHUTDOWN_COMP) {
                    graceful_complete = 1;
                } else if (notification->sn_assoc_change.sac_assoc_id ==
                           stream_assoc_ids[1] &&
                           notification->sn_assoc_change.sac_state == SCTP_COMM_LOST) {
                    abort_complete = 1;
                } else {
                    fprintf(stderr, "unexpected one-to-many lifecycle association=%u state=%u\n",
                            (unsigned int)notification->sn_assoc_change.sac_assoc_id,
                            (unsigned int)notification->sn_assoc_change.sac_state);
                    goto out;
                }
            }
        }
    }
    puts("PASS one-to-many lifecycle: graceful SHUTDOWN completed on association 1 and ABORT reported on association 2");
    puts("PASS one-to-many: one SOCK_SEQPACKET socket maintained two associations and routed replies by association ID");
    rc = 0;
out:
    if (s != NULL) usrsctp_close(s);
    while (usrsctp_finish() != 0) sleep(1);
    return rc;
}


/* -------------------------------------------------------------------------
 * Command-line parsing and feature-test dispatch
 * ------------------------------------------------------------------------- */

int
main(int argc, char **argv)
{
    uint16_t port, local_udp, remote_udp;
    int test_idata = 0, test_reconfig = 0, test_stream_add = 0, test_kernel_reset = 0, test_client_reset = 0, test_auth = 0, test_pr_sctp = 0, test_pr_sctp_rtx = 0, skip_idata = 0, one_to_many = 0, addip = 0;
    uint32_t scheduler = SCTP_SS_ROUND_ROBIN_PACKET;
    int argi;
    if (argc < 6 || argc > 8) { fprintf(stderr, "Usage: %s address sctp-port local-udp-port remote-udp-port --idata-only|--reconfig-only|--stream-add-only|--kernel-reset-only|--client-reset-only|--auth-only|--pr-sctp-only|--pr-sctp-rtx-only|--one-to-many-only [--skip-idata] [--scheduler=0..5]\n", argv[0]); return 2; }
    if (strcmp(argv[5], "--idata-only") == 0) test_idata = 1;
    else if (strcmp(argv[5], "--reconfig-only") == 0) { test_reconfig = 1; test_stream_add = 1; test_kernel_reset = 1; test_client_reset = 1; }
    else if (strcmp(argv[5], "--stream-add-only") == 0) { test_reconfig = 1; test_stream_add = 1; }
    else if (strcmp(argv[5], "--kernel-reset-only") == 0) { test_reconfig = 1; test_kernel_reset = 1; }
    else if (strcmp(argv[5], "--client-reset-only") == 0) { test_reconfig = 1; test_client_reset = 1; }
    else if (strcmp(argv[5], "--auth-only") == 0) { test_reconfig = 1; test_kernel_reset = 1; test_auth = 1; }
    else if (strcmp(argv[5], "--pr-sctp-only") == 0) test_pr_sctp = 1;
    else if (strcmp(argv[5], "--pr-sctp-rtx-only") == 0) { test_pr_sctp = 1; test_pr_sctp_rtx = 1; }
    else if (strcmp(argv[5], "--one-to-many-only") == 0) one_to_many = 1;
    else if (strcmp(argv[5], "--addip-only") == 0) addip = 1;
    else { fprintf(stderr, "invalid feature mode: %s\n", argv[5]); return 2; }
    for (argi = 6; argi < argc; argi++) {
        if (strcmp(argv[argi], "--skip-idata") == 0 && test_idata && !skip_idata) {
            skip_idata = 1;
        } else if (strncmp(argv[argi], "--scheduler=", 12) == 0 && test_idata) {
            char *end;
            unsigned long value = strtoul(argv[argi] + 12, &end, 10);
            if (*end != '\0' || value > SCTP_SS_FIRST_COME) {
                fprintf(stderr, "invalid stream scheduler: %s\n", argv[argi] + 12);
                return 2;
            }
            scheduler = (uint32_t)value;
        } else {
            fprintf(stderr, "invalid optional feature argument: %s\n", argv[argi]);
            return 2;
        }
    }
    requested_scheduler = scheduler;
    if (port_value(argv[2], &port) || port_value(argv[3], &local_udp) || port_value(argv[4], &remote_udp)) { fprintf(stderr, "invalid SCTP or UDP port\n"); return 2; }
    if (one_to_many) return run_one_to_many(port, local_udp, remote_udp);
    if (addip) return run_addip(argv[1], port, local_udp, remote_udp);
    return run(argv[1], port, local_udp, remote_udp, test_idata, skip_idata, test_reconfig, test_stream_add, test_kernel_reset, test_client_reset, test_auth, test_pr_sctp, test_pr_sctp_rtx, scheduler);
}
