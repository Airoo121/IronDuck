/* Diagnostic candidate only: observes original callbacks and preserves all
 * native multiplayer operations. No private group handover is enabled. */
#include "native_ownership.h"
extern T6I32 t6_read_actual_group(T6U8 out[8],T6U32 *out_length);
typedef T6I32 (*ObjectCall)(T6U32);
typedef struct T6ProbeRecord {
    T6U32 magic,version,room_switch_enabled,root_updates,setting_entries,destructors;
    T6U32 last_root,last_child;
    T6I32 group_result,pair_result;
    T6U8 actual_group[8];T6U32 group_length;
    T6NativePair pair;
    T6U32 root_reference_serial,lobby_serial,lobby_reference_serial,child_serial;
} T6ProbeRecord;
volatile T6ProbeRecord t6_probe_record __attribute__((section(".probe_record")));
static T6U32 current_root,current_root_serial;
static T6U32 readable(T6U32 address,T6U32 size) {
    return !(address&3u) && address>=0x08800000u && address<=0x0A000000u-size;
}
static T6U32 word(T6U32 address) { return *(volatile T6U32 *)address; }
static void initialize(void) {
    t6_probe_record.magic=0x52503654u; /* T6PR */
    t6_probe_record.version=1;t6_probe_record.room_switch_enabled=0;
}
T6I32 t6_probe_root_update_o32(T6U32 root) {
    initialize();++t6_probe_record.root_updates;
    if(readable(root,180) && word(root)==0x08BBFF48u) {
        current_root=root;current_root_serial=word(root+16);
        t6_probe_record.last_root=root;
        if(t6_probe_record.root_updates%60u==1u) {
            T6U8 group[8];T6U32 length=0,i;
            T6I32 result=t6_read_actual_group(group,&length);
            t6_probe_record.group_result=result;
            if(result==T6_OK) {
                for(i=0;i<8;++i)t6_probe_record.actual_group[i]=group[i];
                t6_probe_record.group_length=length;
            }
        }
    } else current_root=current_root_serial=0;
    return ((ObjectCall)0x08A072D8u)(root);
}
T6I32 t6_probe_setting_entry_o32(T6U32 child) {
    T6NativePair pair;T6I32 result=T6_ERR_STATE;T6U32 i;
    initialize();++t6_probe_record.setting_entries;t6_probe_record.last_child=child;
    if(current_root && readable(current_root,180) && word(current_root+16)==current_root_serial) {
        result=t6_native_accepted_pair(current_root,child,&pair);
        if(readable(child,120) && word(child)==0x08BC0B10u) {
            T6U32 parent=word(child+96);
            if(readable(parent,608) && word(parent)==0x08BC0310u) {
                t6_probe_record.root_reference_serial=word(current_root+156);
                t6_probe_record.lobby_serial=word(parent+16);
                t6_probe_record.lobby_reference_serial=word(parent+604);
                t6_probe_record.child_serial=word(child+16);
            }
        }
    }
    t6_probe_record.pair_result=result;
    if(result==T6_OK)for(i=0;i<sizeof(pair);++i)((volatile T6U8 *)&t6_probe_record.pair)[i]=((T6U8 *)&pair)[i];
    /* This original entry runs exactly once, even if the diagnostic rejected
     * the binding or the original network API is not currently connected. */
    return ((ObjectCall)0x08A0BDA0u)(child);
}
static T6I32 destructor(T6U32 root,T6U32 native) {
    initialize();++t6_probe_record.destructors;
    if(current_root==root)current_root=current_root_serial=0;
    return ((ObjectCall)native)(root);
}
T6I32 t6_probe_root_destructor_a_o32(T6U32 root) {return destructor(root,0x08A071E8u);}
T6I32 t6_probe_root_destructor_b_o32(T6U32 root) {return destructor(root,0x08A07260u);}
