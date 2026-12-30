/* Read-only observation for the next ISO integration check. This component
 * never arms the migration gate, changes a native state, or moves a group.
 */
#include "native_lifecycle_probe.h"
#include "native_membership.h"
extern T6I32 t6_probe_root_update_o32(T6U32 root);
extern T6I32 t6_probe_root_destructor_a_o32(T6U32 root);
extern T6I32 t6_probe_root_destructor_b_o32(T6U32 root);
typedef T6I32 (*ObjectCall)(T6U32);
typedef T6I32 (*VoidCall)(void);
typedef T6U32 (*TimeCall)(void);
volatile T6LifecycleRecord t6_lifecycle_record __attribute__((section(".lifecycle_record")));
static T6U32 cached_root,cached_serial,observing;
static T6LifecycleEvent last_event;
static T6U32 has_event;
static T6U32 word(T6U32 address) {return *(volatile T6U32 *)address;}
static T6U32 range(T6U32 address,T6U32 size) {
    return !(address&3u) && address>=0x08800000u && address<=0x0A000000u-size;
}
static void initialize(void) {
    t6_lifecycle_record.magic=0x4C503654u; /* T6PL */
    t6_lifecycle_record.version=1;
}
static T6U32 valid_root(void) {
    return range(cached_root,180) && word(cached_root)==0x08BBFF48u
        && word(cached_root+16)==cached_serial;
}
static void capture(T6U32 parent) {
    T6LifecycleEvent event;T6U32 child,type=0,i,changed=0,connection;
    if(!valid_root() || !range(parent,360) || word(parent)!=0x08BC1558u
        || word(cached_root+152)!=parent || word(cached_root+156)!=word(parent+16)
        || !range(word(parent+96),8) || word(cached_root+132)!=word(parent+96)
        || word(parent+356)!=0x08BC168Cu) {
        ++t6_lifecycle_record.validation_errors;return;
    }
    child=word(parent+348);
    if(child) {
        if(!range(child,100) || word(child+16)!=word(parent+352) || word(child+96)!=parent) {
            ++t6_lifecycle_record.validation_errors;return;
        }
        type=word(child);
    }
    event.time=((TimeCall)0x08B88EC0u)();event.root=cached_root;event.parent=parent;
    event.desired=word(parent+328);event.child=child;event.child_type=type;
    event.output=word(word(parent+96));event.origin=word(word(parent+96)+4);
    connection=word(0x08C19D4Cu);event.connection=connection;
    event.native_state=event.native_operation=0xffffffffu;
    if(range(connection,64) && word(connection)==0x08BBEFB8u) {
        event.native_state=word(connection+12);event.native_operation=word(connection+8);
    }
    event.packet_active=word(0x08C19D78u);
    t6_lifecycle_record.root=cached_root;t6_lifecycle_record.root_serial=cached_serial;
    t6_lifecycle_record.parent=parent;t6_lifecycle_record.parent_serial=word(parent+16);
    t6_lifecycle_record.context=word(parent+96);t6_lifecycle_record.desired=event.desired;
    t6_lifecycle_record.child=child;t6_lifecycle_record.child_serial=child?word(child+16):0;
    t6_lifecycle_record.child_type=type;t6_lifecycle_record.output=event.output;
    t6_lifecycle_record.origin=event.origin;t6_lifecycle_record.connection=connection;
    t6_lifecycle_record.native_state=event.native_state;t6_lifecycle_record.native_operation=event.native_operation;
    t6_lifecycle_record.last_time=event.time;
    /* Compare scene changes, not timestamps. Keep a bounded chronological
     * ring even after the original rematch parent has exited or been freed.
     */
    for(i=1;i<sizeof(event)/4;++i)
        if(((T6U32 *)&event)[i]!=((T6U32 *)&last_event)[i])changed=1;
    if(!has_event || changed) {
        T6U32 index=t6_lifecycle_record.event_next;
        for(i=0;i<sizeof(event);++i)
            ((volatile T6U8 *)&t6_lifecycle_record.events[index])[i]=((T6U8 *)&event)[i];
        for(i=0;i<sizeof(event);++i)
            ((volatile T6U8 *)&last_event)[i]=((T6U8 *)&event)[i];
        has_event=1;
        t6_lifecycle_record.event_next=(index+1u)%T6_LIFECYCLE_EVENTS;
        if(t6_lifecycle_record.event_count<T6_LIFECYCLE_EVENTS)++t6_lifecycle_record.event_count;
    }
}
T6I32 t6_lifecycle_root_update_o32(T6U32 root) {
    initialize();++t6_lifecycle_record.root_updates;
    if(range(root,180) && word(root)==0x08BBFF48u) {
        cached_root=root;cached_serial=word(root+16);
    } else cached_root=cached_serial=0;
    return t6_probe_root_update_o32(root);
}
static void forget(T6U32 root) {
    initialize();++t6_lifecycle_record.destructors;
    if(root==cached_root)cached_root=cached_serial=0;
}
T6I32 t6_lifecycle_root_destructor_a_o32(T6U32 root) {
    forget(root);return t6_probe_root_destructor_a_o32(root);
}
T6I32 t6_lifecycle_root_destructor_b_o32(T6U32 root) {
    forget(root);return t6_probe_root_destructor_b_o32(root);
}
T6I32 t6_lifecycle_rematch_update_o32(T6U32 parent) {
    T6I32 result;initialize();++t6_lifecycle_record.rematch_updates;
    capture(parent);
    if(range(parent,360) && word(parent)==0x08BC1558u && word(parent+328)<15)
        ++t6_lifecycle_record.states[word(parent+328)];
    result=((ObjectCall)0x08A11388u)(parent);
    t6_lifecycle_record.last_native_result=result;
    capture(parent);return result;
}
T6I32 t6_lifecycle_frame_o32(void) {
    T6I32 result;initialize();++t6_lifecycle_record.frame_ticks;
    /* Keep the complete original frame path and result. At most one SDK
     * discovery sample per sixty frames; no network action is issued.
     */
    result=((VoidCall)0x089BC078u)();
    if(!observing && t6_lifecycle_record.frame_ticks%60u==1u) {
        T6RuntimeObservation observation;T6U8 local[6];T6U32 i;T6I32 code;
        observing=1;
        for(i=0;i<6;++i)local[i]=*(volatile T6U8 *)(0x08C19D54u+i);
        code=t6_membership_observe(local,(const T6U8 *)0,&observation);
        t6_lifecycle_record.sample_result=code;
        if(code==T6_OK) {
            t6_lifecycle_record.connected=observation.connected;
            t6_lifecycle_record.member_count=observation.member_count;
            t6_lifecycle_record.peer_ready=observation.peer_ready;
            for(i=0;i<8;++i)t6_lifecycle_record.group[i]=observation.group[i];
            t6_lifecycle_record.group_length=observation.group_length;
        }
        observing=0;
    }
    return result;
}
T6U32 t6_lifecycle_record_size(void) {return sizeof(T6LifecycleRecord);}
