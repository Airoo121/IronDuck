#ifndef T6_NATIVE_ADAPTER_H
#define T6_NATIVE_ADAPTER_H
#include "runtime.h"
#define T6_ADAPTER_EVENTS 16u
typedef struct T6AdapterRecord {
    T6U32 magic,version,frames,root_updates,setting_entries,setting_exits,rematch_updates,destructors;
    T6I32 pair_result,tick_result;
    T6U32 lifecycle,protocol_state,gate_phase,match_id,operation,pending_kind;
    T6I32 failure,sdk_result,sdk_connected;
    T6U32 member_count,peer_ready,full_return,rematch_hold,event_count,event_next,last_time,root,rematch_parent;
    T6U8 main_group[8],actual_group[8];
    T6U32 events[T6_ADAPTER_EVENTS][8];
    T6U32 failure_stage,drain_tx,drain_rx,drain_tx_states,drain_rx_states,return_state;
    T6I32 gate_error,control_socket;
    T6U32 match_released,setting_gone,pending_packet;
    T6I32 last_return_result;
} T6AdapterRecord;
extern volatile T6AdapterRecord t6_adapter_record;
/* Production ports, linked with the actual controller rather than test ports.
 * Callbacks are serialized on the observed frame-serviced guest path.
 */
T6I32 t6_adapter_accept(T6U32 root,T6U32 child,const T6U8 nonce[16],T6U32 now);
T6I32 t6_adapter_tick(T6U32 now);
T6Runtime *t6_adapter_runtime(void);
T6I32 t6_adapter_root_update(T6U32 root);
T6I32 t6_adapter_setting_entry(T6U32 child);
T6I32 t6_adapter_setting_exit(T6U32 child);
T6I32 t6_adapter_rematch_update(T6U32 parent);
T6I32 t6_adapter_root_destructor_a(T6U32 root);
T6I32 t6_adapter_root_destructor_b(T6U32 root);
T6I32 t6_adapter_frame(void);
T6I32 t6_adapter_pool_created(T6U32 core,T6U32 pool);
T6I32 t6_adapter_adhoc_term(void);
T6I32 t6_adapter_alive(T6U32 task);
T6I32 t6_adapter_matching(T6U32 task);
T6I32 t6_adapter_service(T6U32 task);
#endif
