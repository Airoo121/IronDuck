#ifndef T6_PRIVATE_ROOM_RUNTIME_H
#define T6_PRIVATE_ROOM_RUNTIME_H
#include "protocol.h"

/* Main-thread orchestration. Binding is permitted only AFTER the original
 * game accepted this exact opponent. The native adapter owns all object
 * validation and cleanup; these functions never dereference game objects.
 */
#define T6_RUNTIME_SEND_TIMEOUT_US 2000000u
#define T6_RUNTIME_CLEANUP_TIMEOUT_US 5000000u
#define T6_RUNTIME_ACTION_BUDGET 8u
#define T6_PORT_RETRY 1
#define T6_PORT_DRAIN 2
enum T6RuntimeState { T6_RUNTIME_EMPTY=0, T6_RUNTIME_RUNNING,
                      T6_RUNTIME_CLEANUP, T6_RUNTIME_COMPLETE, T6_RUNTIME_FAILED };
/* COMPLETE also covers a failed session whose native port proved recovery;
 * failure remains available until the next bind. FAILED means cleanup was
 * not proved before its deadline and must not rebind uncertain ownership. */
typedef struct T6Runtime {
    T6Coordinator coordinator;
    T6Action pending;
    T6U32 lifecycle, child, pending_valid, pending_since;
    T6U32 callback_kind, callback_operation, observed_connected;
    T6U32 now, cleanup_deadline, has_now, accepted_peer_ready;
    T6U32 acceptance_deadline, waiting_invite;
    T6I32 failure;
} T6Runtime;
typedef struct T6RuntimeObservation {
    /* -1: no reliable status sample; 0: disconnected; 1: connected.
     * Actual group must be read from GetParameter between two GetState calls.
     * Include only current members, never stale last_recv==0 peer records.
     */
    T6I32 connected;
    T6U8 group[8];
    T6U32 group_length, peer_ready, member_count;
    T6U8 members[T6_MAX_KNOWN][6];
} T6RuntimeObservation;

T6I32 t6_runtime_bind(T6Runtime *r, T6U32 child, const T6U8 local[6],
                     const T6U8 peer[6], const T6U8 main_group[8],
                     T6U32 main_length, const T6U8 nonce[16], T6U32 now_us);
T6I32 t6_runtime_step(T6Runtime *r, const T6RuntimeObservation *observation,
                     T6U32 now_us);
T6I32 t6_runtime_receive(T6Runtime *r, const T6U8 packet[64], T6U32 size,
                        const T6U8 sender[6], T6U32 now_us);
T6I32 t6_runtime_finished(T6Runtime *r, T6U32 now_us);
T6I32 t6_runtime_rematch(T6Runtime *r, T6U32 now_us);
T6I32 t6_runtime_leave(T6Runtime *r, T6U32 now_us);
T6I32 t6_runtime_abort(T6Runtime *r, T6I32 error, T6U32 now_us);
T6U32 t6_runtime_size(void);

/* Native adapter contract, O32 internally. All operations are nonblocking.
 * Zero means applied; RETRY means leave the action at the head; negative
 * means fail closed and ask offline() to clean up the OWNED session.
 * DRAIN is a bounded native-queue wait before a control send, distinct from
 * socket backpressure. It uses the group-move deadline, never an unlimited
 * send retry. A successful send must precede disconnect/join operations.
 * main()/offline() return zero only once the original child is safely gone.
 * start()/rematch() must advance queue freshness before releasing native I/O.
 * The adapter must keep native teardown and its own group operations ordered.
 */
T6I32 t6_port_send(const T6Action *a);
T6I32 t6_port_hold(T6Runtime *r, T6U32 reason);
T6I32 t6_port_disconnect(T6Runtime *r, T6U32 operation);
T6I32 t6_port_join(T6Runtime *r, const T6U8 group[8], T6U32 length, T6U32 operation);
T6I32 t6_port_start(T6Runtime *r, T6U32 match_id);
T6I32 t6_port_rematch(T6Runtime *r, T6U32 match_id);
T6I32 t6_port_main(T6Runtime *r, T6U32 reason);
T6I32 t6_port_offline(T6Runtime *r, T6I32 failure);
T6I32 t6_port_reject(T6Runtime *r, const T6U8 peer[6]);
#endif
