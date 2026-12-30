#include "control_channel.h"
#include "transport.h"

#define WOULD_BLOCK ((T6I32)0x80410709u)
extern T6I32 t6_psp_pdp_delete(T6I32 descriptor,T6U32 flags);
static T6I32 descriptor;
static T6U8 receive_buffer[T6_CONTROL_RX_BYTES];
static T6U32 valid_mac(const T6U8 *mac) {
    T6U32 i,nonzero=0;
    if (!mac || mac[0]&1u) return 0;
    for(i=0;i<6;++i)nonzero|=mac[i];
    return nonzero!=0;
}
T6I32 t6_control_socket(void) { return descriptor; }
T6I32 t6_control_open(const T6U8 local[6]) {
    T6I32 result;
    if (!valid_mac(local)) return T6_ERR_ARGUMENT;
    if (descriptor>0) return T6_ERR_STATE;
    result=t6_psp_pdp_create(local,T6_CONTROL_PORT,8192,0);
    if(result<=0)return result?result:T6_ERR_STATE;
    descriptor=result;return T6_OK;
}
T6I32 t6_control_close(void) {
    T6I32 result;
    if(descriptor<=0)return T6_OK;
    result=t6_psp_pdp_delete(descriptor,0);
    if(result<0)return result;
    descriptor=0;return T6_OK;
}
T6I32 t6_control_adhoc_term(void) {
    T6I32 result;
    (void)t6_control_close();
    result=((T6I32 (*)(void))0x08B89150u)();
    if(result==0)descriptor=0;
    return result;
}
T6I32 t6_control_send(const T6Action *action) {
    T6U32 i;
    if(!action || action->kind!=T6_ACT_SEND || !valid_mac(action->peer))
        return T6_ERR_ARGUMENT;
    for(i=0;i<6;++i)if(action->peer[i]!=action->packet[14+i])return T6_ERR_ARGUMENT;
    if(descriptor<=0)return T6_ERR_STATE;
    return t6_psp_pdp_send(descriptor,action->peer,T6_CONTROL_PORT,
                          action->packet,T6_PACKET_SIZE,0,1);
}
T6I32 t6_control_poll(T6Coordinator *coordinator,T6U32 now_us) {
    T6U32 iteration;
    if(!coordinator || descriptor<=0)return T6_ERR_STATE;
    for(iteration=0;iteration<T6_CONTROL_RX_BUDGET;++iteration) {
        T6U8 sender[6];T6U16 port=0;
        T6U32 size=sizeof(receive_buffer);
        T6I32 result=t6_psp_pdp_recv(descriptor,sender,&port,receive_buffer,&size,0,1);
        if(result==WOULD_BLOCK)return T6_OK;
        if(result<0)return result;
        if(size!=T6_PACKET_SIZE || port!=T6_CONTROL_PORT || !valid_mac(sender))continue;
        result=t6_receive(coordinator,receive_buffer,size,sender,now_us);
        if(result<0)return result;
    }
    return T6_OK;
}
