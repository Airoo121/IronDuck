#include "native_connection.h"
#include "migration_gate.h"
extern T6I32 t6_read_actual_group(T6U8 out[8],T6U32 *out_length);
typedef T6I32 (*ObjectCall)(T6U32);
typedef T6I32 (*StateCall)(T6I32 *);
static T6U32 connection,last_operation,pending_kind;
static T6U32 word(T6U32 address) {return *(volatile T6U32 *)address;}
static T6U32 valid(void) {
    return !(connection&3u) && connection>=0x08800000u && connection<=0x0A000000u-64u
        && word(connection)==0x08BBEFB8u && word(0x08C19D4Cu)==connection
        && word(0x08C19D50u)==0;
}
static T6U32 held(void) {
    T6U32 phase=t6_gate_phase();return phase==T6_GATE_MOVING || phase==T6_GATE_RETURN;
}
static T6I32 status(T6I32 *out) {
    T6I32 result=((StateCall)0x08B89198u)(out);
    if(result!=0)return result<0?result:T6_ERR_STATE;
    return *out>=0 && *out<=3?T6_OK:T6_ERR_STATE;
}
static T6U32 valid_group(const T6U8 *group,T6U32 length) {
    T6U32 i;if(!group || !length || length>8)return 0;
    for(i=0;i<8;++i) {
        T6U8 c=group[i];
        if(i>=length){if(c)return 0;}
        else if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')))return 0;
    }
    return 1;
}
T6I32 t6_connection_bind(T6U32 candidate) {
    T6I32 actual=-1,result;T6U32 old=connection;
    if(pending_kind)return T6_ERR_STATE;
    connection=candidate;
    if(!valid() || word(connection+8) || word(connection+12)!=1) {
        connection=old;return T6_ERR_STATE;
    }
    result=status(&actual);
    if(result<0 || actual!=1 || !valid()) {connection=old;return result<0?result:T6_ERR_STATE;}
    last_operation=0;return T6_OK;
}
T6I32 t6_connection_disconnect(T6U32 operation) {
    T6I32 actual=-1,result;
    if(!valid() || !held() || !operation)return T6_ERR_STATE;
    if(operation==last_operation && pending_kind==T6_ACT_DISCONNECT)return T6_OK;
    if(operation<=last_operation || pending_kind)return T6_ERR_STATE;
    if(word(connection+8))return T6_IGNORED;
    result=status(&actual);if(result<0)return result;
    if(actual!=0 && actual!=1)return T6_IGNORED;
    if(!valid() || !held() || word(connection+8))return T6_ERR_STATE;
    /* The original function returns true even for an already-disconnected
     * object; subsequent observation must still check actual SDK state. */
    result=((ObjectCall)0x089FE060u)(connection);
    if(!valid())return T6_ERR_STATE;
    if(result!=1)return T6_ERR_STATE;
    last_operation=operation;pending_kind=T6_ACT_DISCONNECT;return T6_OK;
}
T6I32 t6_connection_join(const T6U8 group[8],T6U32 length,T6U32 operation) {
    T6I32 actual=-1,result;T6U32 i;T6U8 previous[8];
    if(!valid_group(group,length))return T6_ERR_ARGUMENT;
    if(!valid() || !held() || !operation)return T6_ERR_STATE;
    if(operation==last_operation && pending_kind==T6_ACT_JOIN) {
        for(i=0;i<8;++i)if(*(volatile T6U8 *)(connection+48+i)!=group[i])return T6_ERR_ARGUMENT;
        return T6_OK;
    }
    if(operation<=last_operation || pending_kind)return T6_ERR_STATE;
    if(word(connection+8) || word(connection+12)!=0)return T6_IGNORED;
    result=status(&actual);if(result<0)return result;
    if(actual!=0)return T6_IGNORED;
    if(!valid() || word(connection+8) || word(connection+12)!=0)return T6_ERR_STATE;
    for(i=0;i<8;++i)previous[i]=*(volatile T6U8 *)(connection+48+i);
    for(i=0;i<8;++i)*(volatile T6U8 *)(connection+48+i)=group[i];
    result=((ObjectCall)0x089FE000u)(connection);
    if(!valid())return T6_ERR_STATE;
    if(result!=1) {
        for(i=0;i<8;++i)*(volatile T6U8 *)(connection+48+i)=previous[i];
        return T6_ERR_STATE;
    }
    last_operation=operation;pending_kind=T6_ACT_JOIN;return T6_OK;
}
T6I32 t6_connection_observe(T6ConnectionObservation *out) {
    T6ConnectionObservation result;T6I32 actual=-1,code;T6U32 i;
    if(!out)return T6_ERR_ARGUMENT;
    if(!valid())return T6_ERR_STATE;
    /* Keep the object's ordinary low-level poll alive while producers and
     * match timers are held. The normal destructive manager poll is excluded. */
    (void)((ObjectCall)0x089FE2E4u)(connection);
    if(!valid())return T6_ERR_STATE;
    code=status(&actual);if(code<0)return code;
    result.connected=-1;result.operation=last_operation;result.completed_kind=0;
    result.group_length=0;for(i=0;i<8;++i)result.group[i]=0;
    if(actual==0 && word(connection+12)==0 && word(connection+8)==0) {
        result.connected=0;
        if(pending_kind==T6_ACT_DISCONNECT)result.completed_kind=pending_kind;
    } else if(actual==1 && word(connection+12)==1 && word(connection+8)==0) {
        code=t6_read_actual_group(result.group,&result.group_length);
        if(code!=T6_OK)return code;
        if(!valid() || word(connection+12)!=1 || word(connection+8)!=0)return T6_IGNORED;
        result.connected=1;
        if(pending_kind==T6_ACT_JOIN)result.completed_kind=pending_kind;
    }
    if(result.completed_kind)pending_kind=0;
    for(i=0;i<sizeof(result);++i)((T6U8 *)out)[i]=((T6U8 *)&result)[i];
    return T6_OK;
}
