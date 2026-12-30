#ifndef T6_QUEUE_GUARD_H
#define T6_QUEUE_GUARD_H
#include "protocol.h"

/* Exact TEST37 native transmit pool: sixty fixed objects. Bind only after
 * validating the current manager/core/pool chain. Do not bind arbitrary RAM.
 * Native birth hook precedes publication into a peer's transmit deque.
 */
#define T6_NATIVE_TX_SLOTS 60u
#define T6_NATIVE_POOL_BYTES 0x23A8u
#define T6_NATIVE_TX_OFFSET 0xF8u
#define T6_NATIVE_TX_STRIDE 0x4Cu
T6I32 t6_queue_bind(T6U32 pool);
T6I32 t6_queue_advance(void);
T6I32 t6_queue_drain(T6U32 enable);
extern volatile T6U32 t6_queue_draining;
T6I32 t6_queue_record(T6U32 message);
T6U32 t6_queue_admit(T6U32 message);
T6U32 t6_queue_begin_packet(void);
T6U32 t6_queue_prepare_packet(T6U32 peer);
T6U32 t6_queue_packet_current(void);
T6I32 t6_queue_error(void);
T6U32 t6_queue_enabled(void);
T6U32 t6_queue_filter_enabled(void);
#endif
