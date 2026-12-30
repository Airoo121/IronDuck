#ifndef T6_AUTO_ROOM_PROTOCOL_H
#define T6_AUTO_ROOM_PROTOCOL_H

/* Freestanding executable specification; no emulator/ISO adapter is included.
 * All times are the low 32 bits of a monotonic MICROSECOND clock. Service the
 * controller more often than 2^31 us. Every deadline is below that horizon.
 * Drain actions after each call. A negative return is a fail-closed adapter
 * error: gate native match start and restore the usable network/offline menu.
 * No heap, libc calls, floating point, or 64-bit division is required.
 */
typedef unsigned char T6U8;
typedef unsigned short T6U16;
typedef unsigned int T6U32;
typedef signed int T6I32;
typedef char T6_U32_MUST_BE_32_BITS[sizeof(T6U32) == 4 ? 1 : -1];

#if defined(T6_HOST_DLL) && defined(_MSC_VER)
#define T6_API __declspec(dllexport)
#else
#define T6_API
#endif

#define T6_PACKET_SIZE 64u
#define T6_MAX_KNOWN 32u
#define T6_RECEIVE_WINDOW 32u
#define T6_RETIRED_SESSIONS 8u
#define T6_ACTIONS 32u
#define T6_RETRY_US 400000u
#define T6_INVITE_TIMEOUT_US 15000000u
#define T6_MOVE_TIMEOUT_US 15000000u
#define T6_PEER_TIMEOUT_US 10000000u
#define T6_HEARTBEAT_US 1000000u

enum T6Result {
    T6_OK = 0, T6_IGNORED = 1,
    T6_ERR_ARGUMENT = -1, T6_ERR_STATE = -2, T6_ERR_CLOCK = -3,
    T6_ERR_QUEUE = -4, T6_ERR_COLLISION = -5
};
enum T6Kind {
    T6_INVITE = 1, T6_ACCEPT, T6_DECLINE, T6_CANCEL, T6_PROPOSE, T6_ACK,
    T6_COMMIT, T6_COMMIT_ACK, T6_HELLO, T6_READY, T6_READY_ACK, T6_HEARTBEAT,
    T6_REMATCH, T6_REMATCH_ACK, T6_LEAVE
};
enum T6State {
    T6_MAIN = 0, T6_INVITING, T6_INVITED, T6_WAIT_PROPOSE, T6_PROPOSAL,
    T6_WAIT_COMMIT, T6_COMMITTING, T6_DISCONNECTING, T6_JOINING,
    T6_PROBING, T6_ACTIVE, T6_RESULTS, T6_RETURN_DISCONNECT, T6_RETURN_JOIN,
    T6_OFFLINE
};
enum T6ActionKind {
    T6_ACT_SEND = 1, T6_ACT_INVITATION, T6_ACT_HOLD_MATCH,
    T6_ACT_DISCONNECT, T6_ACT_JOIN, T6_ACT_START_MATCH, T6_ACT_REMATCH,
    T6_ACT_MAIN_READY, T6_ACT_OFFLINE, T6_ACT_REJECT_PEER
};
enum T6Reason {
    T6_REASON_NONE = 0, T6_REASON_DECLINED, T6_REASON_CANCELLED,
    T6_REASON_PEER_LEFT, T6_REASON_HANDOFF, T6_REASON_WRONG_GROUP,
    T6_REASON_PRIVATE_TIMEOUT, T6_REASON_RETURN_TIMEOUT,
    T6_REASON_UNEXPECTED_DISCONNECT, T6_REASON_PEER_TIMEOUT,
    T6_REASON_PLAYER_LEFT, T6_REASON_UNEXPECTED_PEER,
    T6_REASON_SEQUENCE_EXHAUSTED, T6_REASON_MATCH_EXHAUSTED,
    T6_REASON_RETURNED, T6_REASON_MAIN_DISCONNECTED
};

/* SEND contains the exact wire bytes and transport target; JOIN contains the
 * group. Native callbacks must carry operation. REJECT_PEER excludes that MAC
 * from native participants; it cannot eject a client from the stock server.
 * Submit/flush pending SEND before a later DISCONNECT can overtake it.
 */
typedef struct T6Action {
    T6U32 kind, operation, match_id, reason;
    T6U8 peer[6], group[8], packet[T6_PACKET_SIZE];
} T6Action;
typedef struct T6Received {
    T6U32 sequence, used;
    T6U8 packet[T6_PACKET_SIZE];
} T6Received;
typedef struct T6Retired {
    T6U8 peer[6], token[16];
} T6Retired;
typedef struct T6Coordinator {
    T6U8 local[6], peer[6], token[16], main_group[8], room[8], actual_group[8];
    T6U32 main_length, actual_length, state, sequence, match_id, operation;
    T6U32 now, has_now, deadline, retry_at, last_peer;
    T6U32 saw_hello, saw_ready, saw_ready_ack, local_rematch, remote_rematch;
    T6U32 known_count, highest_received, retired_next, retired_count;
    T6U32 action_head, action_count;
    T6I32 error;
    T6U8 known[T6_MAX_KNOWN][6];
    T6Received received[T6_RECEIVE_WINDOW];
    T6Retired retired[T6_RETIRED_SESSIONS];
    T6Action actions[T6_ACTIONS];
} T6Coordinator;

T6_API T6U32 t6_context_size(void);
T6_API T6U32 t6_action_size(void);
T6_API T6U32 t6_state(const T6Coordinator *c);
T6_API T6U32 t6_operation(const T6Coordinator *c);
T6_API T6U32 t6_match_id(const T6Coordinator *c);
T6_API T6I32 t6_pop_action(T6Coordinator *c, T6Action *out);
T6_API T6U32 t6_get_room(const T6Coordinator *c, T6U8 out[8]);
T6_API T6U32 t6_get_actual_group(const T6Coordinator *c, T6U8 out[8]);
T6_API T6I32 t6_private_group(const T6U8 left[6], const T6U8 right[6],
                            const T6U8 token[16], T6U8 out[8]);
T6_API T6I32 t6_init(T6Coordinator *c, const T6U8 local[6],
                   const T6U8 main_group[8], T6U32 main_length,
                   const T6U8 *known_macs, T6U32 known_count);
T6_API T6I32 t6_set_known(T6Coordinator *c, const T6U8 *known_macs, T6U32 count);
T6_API T6I32 t6_invite(T6Coordinator *c, const T6U8 peer[6],
                     const T6U8 token[16], T6U32 now_us);
T6_API T6I32 t6_accept(T6Coordinator *c, T6U32 now_us);
T6_API T6I32 t6_decline(T6Coordinator *c, T6U32 now_us);
T6_API T6I32 t6_cancel(T6Coordinator *c, T6U32 now_us);
T6_API T6I32 t6_leave(T6Coordinator *c, T6U32 now_us);
T6_API T6I32 t6_receive(T6Coordinator *c, const T6U8 *packet, T6U32 length,
                      const T6U8 sender[6], T6U32 now_us);
T6_API T6I32 t6_tick(T6Coordinator *c, T6U32 now_us);
T6_API T6I32 t6_disconnected(T6Coordinator *c, T6U32 operation, T6U32 now_us);
T6_API T6I32 t6_connected(T6Coordinator *c, const T6U8 group[8],
                        T6U32 group_length, T6U32 operation, T6U32 now_us);
T6_API T6I32 t6_members(T6Coordinator *c, const T6U8 *members,
                      T6U32 count, T6U32 now_us);
T6_API T6I32 t6_match_finished(T6Coordinator *c, T6U32 now_us);
T6_API T6I32 t6_request_rematch(T6Coordinator *c, T6U32 now_us);

#endif
