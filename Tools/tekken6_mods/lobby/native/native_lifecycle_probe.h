#ifndef T6_NATIVE_LIFECYCLE_PROBE_H
#define T6_NATIVE_LIFECYCLE_PROBE_H
#include "protocol.h"
#define T6_LIFECYCLE_EVENTS 24u
typedef struct T6LifecycleEvent {
    T6U32 time,root,parent,desired,child,child_type,output,origin;
    T6U32 connection,native_state,native_operation,packet_active;
} T6LifecycleEvent;
typedef struct T6LifecycleRecord {
    T6U32 magic,version,frame_ticks,root_updates,rematch_updates,destructors;
    T6U32 root,root_serial,parent,parent_serial,context,desired,child,child_serial,child_type;
    T6U32 output,origin,connection,native_state,native_operation;
    T6I32 sample_result,connected;
    T6U32 member_count,peer_ready;
    T6U8 group[8];
    T6U32 group_length,last_time,event_count,event_next;
    T6I32 last_native_result;
    T6U32 validation_errors,states[15];
    T6LifecycleEvent events[T6_LIFECYCLE_EVENTS];
} T6LifecycleRecord;
extern volatile T6LifecycleRecord t6_lifecycle_record;
T6I32 t6_lifecycle_root_update_o32(T6U32 root);
T6I32 t6_lifecycle_root_destructor_a_o32(T6U32 root);
T6I32 t6_lifecycle_root_destructor_b_o32(T6U32 root);
T6I32 t6_lifecycle_rematch_update_o32(T6U32 parent);
T6I32 t6_lifecycle_frame_o32(void);
T6U32 t6_lifecycle_record_size(void);
#endif
