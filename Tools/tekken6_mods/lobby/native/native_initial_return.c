#include "native_initial_return.h"
#include "migration_gate.h"
extern T6I32 t6_read_actual_group(T6U8 out[8],T6U32 *out_length);
typedef T6I32 (*ObjectCall)(T6U32);
static T6U32 word(T6U32 address) {return *(volatile T6U32 *)address;}
static T6U32 range(T6U32 address,T6U32 size) {
    return !(address&3u) && address>=0x08800000u && address<=0x0A000000u-size;
}
static T6U32 parent_owned(const T6NativePair *k) {
    return range(k->root,180) && range(k->lobby,608) && range(k->context,12)
        && word(k->root)==0x08BBFF48u && word(k->lobby)==0x08BC0310u
        && word(k->root+16)==k->root_serial && word(k->lobby+16)==k->lobby_serial
        && word(k->root+152)==k->lobby && word(k->root+156)==k->lobby_serial
        && word(k->root+132)==k->context && word(k->lobby+96)==k->context;
}
static T6U32 child_owned(const T6NativePair *k) {
    return parent_owned(k) && range(k->child,120) && word(k->child)==0x08BC0B10u
        && word(k->child+16)==k->child_serial && word(k->child+96)==k->lobby
        && word(k->lobby+600)==k->child && word(k->lobby+604)==k->child_serial;
}
static T6I32 actual_main(const T6NativePair *k) {
    T6U8 group[8];T6U32 i,length=0;T6I32 result;
    if(!range(k->connection,64) || word(0x08C19D4Cu)!=k->connection
        || word(k->connection)!=0x08BBEFB8u || word(k->connection+8)
        || word(k->connection+12)!=1 || word(0x08C19D50u))return T6_IGNORED;
    result=t6_read_actual_group(group,&length);if(result!=T6_OK)return result;
    if(length!=k->main_length || !length || length>8)return T6_IGNORED;
    for(i=0;i<8;++i)
        if(group[i]!=k->main_group[i] || group[i]!=*(volatile T6U8 *)(k->connection+48+i))
            return T6_IGNORED;
    return word(0x08C19D4Cu)==k->connection && word(k->connection+12)==1
        && !word(k->connection+8) && !word(0x08C19D50u)?T6_OK:T6_IGNORED;
}
T6I32 t6_initial_return_cancel(const T6NativePair *known) {
    T6U32 phase=t6_gate_phase();T6I32 result;
    if(!known)return T6_ERR_ARGUMENT;
    if((phase!=T6_GATE_RETURN && phase!=T6_GATE_WAIT) || !child_owned(known))return T6_ERR_STATE;
    if(word(known->child+92)>1 || word(0x08BC0B10u+44)!=0x08A09DB8u)return T6_ERR_STATE;
    result=actual_main(known);if(result!=T6_OK)return result;
    /* SDK queries yield in PPSSPP. Ownership and cancellation mode must be
     * checked again before writing even one native word. */
    if(!child_owned(known) || word(known->child+92)>1)return T6_ERR_STATE;
    if(!word(known->child+92) && (word(known->child+68)&word(0x08B8FC20u))) {
        *(volatile T6U32 *)(known->child+92)=1;
        (void)((ObjectCall)0x08A09DB8u)(known->child);
    }
    *(volatile T6U32 *)(known->lobby+580)=4;
    return T6_OK;
}
T6I32 t6_initial_return_detached(const T6NativePair *known) {
    T6I32 result;
    if(!known)return T6_ERR_ARGUMENT;
    if(!parent_owned(known))return T6_ERR_STATE;
    if(word(known->lobby+600)==known->child && word(known->lobby+604)==known->child_serial)
        return T6_IGNORED;
    result=actual_main(known);if(result!=T6_OK)return result;
    if(!parent_owned(known))return T6_ERR_STATE;
    return word(known->lobby+600)!=known->child || word(known->lobby+604)!=known->child_serial?
        T6_OK:T6_IGNORED;
}
