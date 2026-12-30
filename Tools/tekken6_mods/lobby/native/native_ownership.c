#include "native_ownership.h"
#include "queue_guard.h"
extern T6I32 t6_read_actual_group(T6U8 out[8],T6U32 *out_length);
typedef T6I32 (*MacCall)(T6U8 *);
static T6U32 readable(T6U32 address,T6U32 bytes) {
    return !(address&3u) && address>=0x08800000u && address<=0x0A000000u-bytes;
}
static T6U32 word(T6U32 address) { return *(volatile T6U32 *)address; }
static T6U32 typed(T6U32 address,T6U32 size,T6U32 type) {
    return readable(address,size) && word(address)==type;
}
static void copy(T6U8 *out,const volatile T6U8 *in,T6U32 size) {
    while(size--)*out++=*in++;
}
static T6U32 same(const T6U8 *a,const volatile T6U8 *b,T6U32 size) {
    while(size--)if(*a++!=*b++)return 0;return 1;
}
static T6U32 mac_valid(const T6U8 *mac) {
    T6U32 i,nonzero=0;if(mac[0]&1u)return 0;
    for(i=0;i<6;++i)nonzero|=mac[i];return nonzero!=0;
}
T6I32 t6_native_accepted_pair(T6U32 root,T6U32 child,T6NativePair *out) {
    T6NativePair candidate;
    T6U32 manager,tx,rx,slot;
    T6U8 first[6],second[6];T6I32 result;
    if(!out)return T6_ERR_ARGUMENT;
    if(!typed(root,180,0x08BBFF48u) || !typed(child,120,0x08BC0B10u))return T6_ERR_STATE;
    candidate.root=root;candidate.child=child;
    candidate.lobby=word(child+96);candidate.context=word(root+132);
    if(!typed(candidate.lobby,608,0x08BC0310u) || !readable(candidate.context,12))return T6_ERR_STATE;
    if(word(root+152)!=candidate.lobby || word(candidate.lobby+96)!=candidate.context
       || word(candidate.lobby+600)!=child || word(candidate.lobby+580)!=10
       || word(child+104) || word(child+108))return T6_ERR_STATE;
    candidate.root_serial=word(root+16);candidate.lobby_serial=word(candidate.lobby+16);
    candidate.child_serial=word(child+16);
    if(word(root+156)!=candidate.lobby_serial || word(candidate.lobby+604)!=candidate.child_serial)
        return T6_ERR_STATE;
    candidate.connection=word(0x08C19D4Cu);
    if(!typed(candidate.connection,64,0x08BBEFB8u)
       || word(candidate.connection+8)!=0 || word(candidate.connection+12)!=1
       || word(0x08C19D50u)!=0)return T6_ERR_STATE;
    manager=word(0x08C19D7Cu);
    if(!readable(manager,12) || word(0x08C19D78u)!=1)return T6_ERR_STATE;
    candidate.core=word(manager+8);
    if(!readable(candidate.core,152))return T6_ERR_STATE;
    candidate.pool=word(candidate.core+120);tx=word(candidate.core+16);rx=word(candidate.core+68);
    if(!typed(candidate.pool,T6_NATIVE_POOL_BYTES,0x08BB87C0u)
       || !typed(tx,64,0x08BB88B0u) || !typed(rx,64,0x08BB8AF8u))return T6_ERR_STATE;
    /* The observed stock PPSSPP session uses the frame-serviced path. A
     * threaded native-worker configuration needs its own ordering validation
     * before the initial migration adapter is allowed to take ownership. */
    if(word(tx+8)!=1 || word(rx+8)!=1 || word(tx+12) || word(rx+12))return T6_ERR_STATE;
    if(*(volatile T6U16 *)(tx+48)!=1 || *(volatile T6U16 *)(rx+48)!=2)return T6_ERR_STATE;
    result=((MacCall)0x08B894B8u)(candidate.local);
    if(result!=0 || !mac_valid(candidate.local)
       || !same(candidate.local,(volatile T6U8 *)0x08C19D54u,6))return T6_ERR_STATE;
    copy(first,(volatile T6U8 *)0x08C19FA0u,6);
    copy(second,(volatile T6U8 *)0x08C1A000u,6);
    if(!mac_valid(first) || !mac_valid(second) || same(first,second,6))return T6_ERR_STATE;
    slot=same(candidate.local,first,6)?1u:(same(candidate.local,second,6)?2u:0u);
    if(!slot)return T6_ERR_STATE;
    copy(candidate.peer,slot==1?second:first,6);
    result=t6_read_actual_group(candidate.main_group,&candidate.main_length);
    if(result!=T6_OK)return result==T6_IGNORED?T6_ERR_STATE:result;
    if(!same(candidate.main_group,(volatile T6U8 *)(candidate.connection+48),8))return T6_ERR_STATE;
    /* Recheck identities after the imported calls, including the job serials
     * that distinguish a new allocation reusing an old object's address. */
    if(!typed(root,180,0x08BBFF48u) || word(root+16)!=candidate.root_serial
       || word(root+152)!=candidate.lobby || word(root+156)!=candidate.lobby_serial
       || !typed(candidate.lobby,608,0x08BC0310u)
       || word(candidate.lobby+16)!=candidate.lobby_serial
       || word(root+132)!=candidate.context || word(candidate.lobby+96)!=candidate.context
       || word(candidate.lobby+580)!=10
       || word(candidate.lobby+600)!=child || word(candidate.lobby+604)!=candidate.child_serial
       || !typed(child,120,0x08BC0B10u) || word(child+16)!=candidate.child_serial
       || word(child+96)!=candidate.lobby || word(child+104) || word(child+108)
       || word(0x08C19D4Cu)!=candidate.connection || word(candidate.connection+12)!=1
       || word(candidate.connection+8)!=0 || word(0x08C19D50u)!=0
       || word(0x08C19D7Cu)!=manager || word(manager+8)!=candidate.core
       || word(candidate.core+120)!=candidate.pool
       || !same(candidate.local,(volatile T6U8 *)0x08C19D54u,6)
       || !same(first,(volatile T6U8 *)0x08C19FA0u,6)
       || !same(second,(volatile T6U8 *)0x08C1A000u,6))
        return T6_ERR_STATE;
    copy((T6U8 *)out,(T6U8 *)&candidate,sizeof(candidate));return T6_OK;
}
