#include "native_membership.h"
extern T6I32 t6_read_actual_group(T6U8 out[8],T6U32 *out_length);
typedef T6I32 (*StateCall)(T6I32 *);
typedef T6I32 (*PeerCall)(T6I32 *,T6U8 *);
#define ROW_BYTES 152u
static T6U8 rows[ROW_BYTES*T6_MAX_KNOWN];
static volatile T6U32 sampling;
static T6U32 word(T6U32 address) {return *(volatile T6U32 *)address;}
static T6U32 same(const T6U8 *a,const T6U8 *b,T6U32 size) {
    while(size--)if(*a++!=*b++)return 0;return 1;
}
static T6U32 mac_valid(const T6U8 *a) {
    T6U32 i,n=0;if(a[0]&1u)return 0;
    for(i=0;i<6;++i)n|=a[i];return n!=0;
}
static T6U32 u32(const T6U8 *a) {
    return (T6U32)a[0]|((T6U32)a[1]<<8)|((T6U32)a[2]<<16)|((T6U32)a[3]<<24);
}
static T6U32 native_matches(T6U32 connection,const T6U8 local[6],const T6U8 group[8]) {
    return !(connection&3u) && connection>=0x08800000u && connection<=0x0A000000u-64u
        && word(0x08C19D4Cu)==connection && word(0x08C19D50u)==0
        && word(connection)==0x08BBEFB8u && !word(connection+8) && word(connection+12)==1
        && same(local,(const T6U8 *)0x08C19D54u,6)
        && same(group,(const T6U8 *)(connection+48),8);
}
static T6I32 sample(const T6U8 local[6],const T6U8 peer[6],T6RuntimeObservation *out) {
    T6RuntimeObservation result;T6U8 group_after[8];
    T6U32 i,j,length_after,connection;T6I32 actual=-1,code,required=0,used,after=0;
    for(i=0;i<sizeof(result);++i)((T6U8 *)&result)[i]=0;
    result.connected=-1;
    code=((StateCall)0x08B89198u)(&actual);if(code!=0)return code<0?code:T6_ERR_STATE;
    if(actual==0) {
        /* Do not label cached native-connected/operation-pending as fully
         * disconnected. The preserving connection observer must finish first.
         */
        connection=word(0x08C19D4Cu);
        if(connection) {
            if((connection&3u) || connection<0x08800000u || connection>0x0A000000u-64u
               || word(connection)!=0x08BBEFB8u || word(connection+8) || word(connection+12))
                return T6_IGNORED;
        }
        result.connected=0;
    } else if(actual==1) {
        code=t6_read_actual_group(result.group,&result.group_length);if(code!=0)return code;
        connection=word(0x08C19D4Cu);
        if(!native_matches(connection,local,result.group))return T6_IGNORED;
        code=((PeerCall)0x08B891A8u)(&required,(T6U8 *)0);
        if(code!=0)return code<0?code:T6_ERR_STATE;
        if(!native_matches(connection,local,result.group))return T6_IGNORED;
        if(required<0 || required%(T6I32)ROW_BYTES || required>(T6I32)sizeof(rows))return T6_ERR_ARGUMENT;
        used=required;
        if(required) {
            /* Clear the entire bounded buffer; the imported API receives only
             * the checked capacity, never a possibly oversized required size.
             */
            for(i=0;i<sizeof(rows);++i)rows[i]=0;
            code=((PeerCall)0x08B891A8u)(&used,rows);
            if(code!=0)return code<0?code:T6_ERR_STATE;
            if(!native_matches(connection,local,result.group))return T6_IGNORED;
            if(used<0 || used>required || used%(T6I32)ROW_BYTES)return T6_ERR_ARGUMENT;
        }
        /* GetPeerList silently truncates to capacity in stock PPSSPP. A second
         * size query catches additions/removals during its yielding calls.
         */
        code=((PeerCall)0x08B891A8u)(&after,(T6U8 *)0);
        if(code!=0)return code<0?code:T6_ERR_STATE;
        if(!native_matches(connection,local,result.group))return T6_IGNORED;
        if(after!=used)return T6_IGNORED;
        code=t6_read_actual_group(group_after,&length_after);if(code!=0)return code;
        if(length_after!=result.group_length || !same(group_after,result.group,8)
           || !native_matches(connection,local,result.group))return T6_IGNORED;
        for(i=0;i<(T6U32)used/ROW_BYTES;++i) {
            const T6U8 *row=rows+i*ROW_BYTES,*mac=row+132;
            T6U32 expected=i+1<(T6U32)used/ROW_BYTES?(T6U32)(rows+(i+1)*ROW_BYTES):0;
            if(u32(row)!=expected)return T6_ERR_ARGUMENT;
            /* Ignore departed/timed-out peers even if an SDK supplies such a
             * row. A stale MAC must never make character selection ready. */
            if(!u32(row+144) && !u32(row+148))continue;
            if(!mac_valid(mac))return T6_ERR_ARGUMENT;
            for(j=0;j<result.member_count;++j)
                if(same(mac,result.members[j],6))return T6_ERR_ARGUMENT;
            for(j=0;j<6;++j)result.members[result.member_count][j]=mac[j];
            ++result.member_count;
            if(peer && same(mac,peer,6))result.peer_ready=1;
        }
        result.connected=1;
    } else if(actual<0 || actual>3)return T6_ERR_STATE;
    for(i=0;i<sizeof(result);++i)((T6U8 *)out)[i]=((T6U8 *)&result)[i];
    return T6_OK;
}
T6I32 t6_membership_observe(const T6U8 local[6],const T6U8 peer[6],T6RuntimeObservation *out) {
    T6I32 result;
    if(!local || !out || !mac_valid(local) || (peer && (!mac_valid(peer) || same(local,peer,6))))
        return T6_ERR_ARGUMENT;
    if(sampling)return T6_IGNORED;
    sampling=1;result=sample(local,peer,out);sampling=0;return result;
}
