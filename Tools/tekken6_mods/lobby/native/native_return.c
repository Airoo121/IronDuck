#include "native_return.h"
#include "migration_gate.h"
typedef T6I32 (*ObjectCall)(T6U32);
typedef T6I32 (*StateCall)(T6I32 *);
#define ADHOCCTL_NOT_INITIALIZED ((T6I32)0x80410B08u)
static T6U32 owner_root,owner_parent,owner_context,root_serial,parent_serial,state;
static T6U32 word(T6U32 address) {return *(volatile T6U32 *)address;}
static void put(T6U32 address,T6U32 value) {*(volatile T6U32 *)address=value;}
static T6U32 range(T6U32 address,T6U32 size) {
    return !(address&3u) && address>=0x08800000u && address<=0x0A000000u-size;
}
static T6U32 owned(void) {
    return range(owner_root,160) && range(owner_parent,360) && range(owner_context,8)
        && word(owner_root)==0x08BBFF48u && word(owner_parent)==0x08BC1558u
        && word(owner_root+16)==root_serial && word(owner_parent+16)==parent_serial
        && word(owner_root+152)==owner_parent && word(owner_root+156)==parent_serial
        && word(owner_root+132)==owner_context && word(owner_parent+96)==owner_context
        && word(owner_parent+356)==0x08BC168Cu;
}
static T6U32 child_type(T6U32 type) {
    /* Exact final types constructed by this rematch state table. The shared
     * base type is deliberately excluded. vtable+44 is the native no-op
     * cancel notification; the scheduler sees +92 and executes normal exit.
     */
    switch(type) {
    case 0x08BC2428u: case 0x08BC2360u: case 0x08BC2298u:
    case 0x08BC2068u: case 0x08BC1FA0u: case 0x08BC1ED8u:
    case 0x08BC1E10u: case 0x08BC1BB0u: case 0x08BC1AE8u:
    case 0x08BC1908u: case 0x08BC1798u: return 1;
    default:return 0;
    }
}
static T6I32 cancel_current(void) {
    T6U32 child=word(owner_parent+348),type;
    if(!child)return T6_OK;
    if(!range(child,100) || word(child+16)!=word(owner_parent+352)
        || word(child+96)!=owner_parent)return T6_ERR_STATE;
    type=word(child);
    if(!child_type(type) || word(type+44)!=0x08A118A0u)return T6_ERR_STATE;
    if(word(child+92)>1)return T6_ERR_STATE;
    if(word(child+92)==1)return T6_OK;
    if(word(child+68)&word(0x08B8FC20u)) {
        put(child+92,1);
        (void)((ObjectCall)0x08A118A0u)(child);
        if(!owned())return T6_ERR_STATE;
    }
    /* Retain child/reference/serial. Only the original scheduler may clear
     * or free it. Changing desired state waits for that ordinary exit. */
    return T6_OK;
}
T6I32 t6_return_bind(T6U32 root,T6U32 parent) {
    if(state==T6_RETURN_CLEANING || state==T6_RETURN_PUBLISHED)return T6_ERR_STATE;
    if((t6_gate_phase()!=T6_GATE_PRIVATE && t6_gate_phase()!=T6_GATE_RETURN)
        || !range(root,160) || !range(parent,360))
        return T6_ERR_STATE;
    if(word(root)!=0x08BBFF48u || word(parent)!=0x08BC1558u
        || word(root+152)!=parent || word(root+156)!=word(parent+16)
        || !range(word(root+132),8) || word(root+132)!=word(parent+96)
        || word(parent+356)!=0x08BC168Cu)return T6_ERR_STATE;
    owner_root=root;owner_parent=parent;owner_context=word(root+132);
    root_serial=word(root+16);parent_serial=word(parent+16);state=T6_RETURN_BOUND;
    return T6_OK;
}
T6I32 t6_return_begin(void) {
    T6I32 result;
    if(!owned())return T6_ERR_STATE;
    if(state==T6_RETURN_CLEANING && t6_gate_phase()==T6_GATE_RETURN)return T6_OK;
    if(state!=T6_RETURN_BOUND || (t6_gate_phase()!=T6_GATE_PRIVATE && t6_gate_phase()!=T6_GATE_RETURN))return T6_ERR_STATE;
    /* Validate/cancel before changing global guards. An unknown or recycled
     * child cannot leave the native lobby globally frozen. */
    result=cancel_current();if(result!=T6_OK)return result;
    if(t6_gate_phase()!=T6_GATE_RETURN && t6_gate_return()!=T6_OK)return T6_ERR_STATE;
    put(owner_parent+328,2);state=T6_RETURN_CLEANING;return T6_OK;
}
T6I32 t6_return_update(T6U32 parent) {
    T6I32 result,actual=-1,code;T6U32 before_output,before_origin;
    if(parent!=owner_parent || state!=T6_RETURN_CLEANING)
        return ((ObjectCall)0x08A11388u)(parent);
    if(!owned() || t6_gate_phase()!=T6_GATE_RETURN)return T6_ERR_STATE;
    before_output=word(owner_context);before_origin=word(owner_context+4);
    /* Skip the rematch health classifier only for the owned intentional
     * return. This is the original state dispatcher, not a replacement for
     * the Disconnecting child. The child still performs native full cleanup.
     */
    result=((ObjectCall)0x08A10B84u)(parent);
    if(!owned())return T6_ERR_STATE;
    if(result!=3)return result;
    if(word(parent+328)!=11 || word(parent+348)!=0
        || word(owner_context)!=1000 || word(owner_context+4)!=1003) {
        put(owner_context,before_output);put(owner_context+4,before_origin);
        return T6_ERR_STATE;
    }
    code=((StateCall)0x08B89198u)(&actual);
    if(!owned())return T6_ERR_STATE;
    /* A native cached state, or SDK disconnect alone, is insufficient. Wait
     * for packet application shutdown AND destruction of the old connection.
     */
    /* The native destructive path also terminates adhocctl. GetState then
     * returns NOT_INITIALIZED instead of state0. Accept that exact status
     * ONLY at this owned terminal boundary with both native objects gone.
     * The original fresh lobby is responsible for initialization/connect. */
    if(!((code==0 && actual==0) || code==ADHOCCTL_NOT_INITIALIZED)
        || word(0x08C19D78u) || word(0x08C19D4Cu)) {
        put(owner_context,before_output);put(owner_context+4,before_origin);
        return code<0&&code!=ADHOCCTL_NOT_INITIALIZED?code:0;
    }
    put(owner_context,1002);state=T6_RETURN_PUBLISHED;return result;
}
T6U32 t6_return_state(void) {return state;}
T6I32 t6_return_forget(T6U32 root) {
    if(root!=owner_root)return T6_IGNORED;
    owner_root=owner_parent=owner_context=root_serial=parent_serial=state=0;
    return T6_OK;
}
