#include "native_ownership.h"
#include "migration_gate.h"
#include "queue_guard.h"
volatile T6U32 t6_drain_tx,t6_drain_rx,t6_drain_tx_states,t6_drain_rx_states;

/* Check only during the held initial setting. Native packet pumping remains
 * enabled in WAIT together with original lobby message consumers to finish
 * outstanding invitation acknowledgements. Gate MOVING and transport HOLD must be
 * published immediately after the bilateral control barrier, on this same
 * frame-serviced guest thread. This function itself does not move any group.
 */
T6I32 t6_native_handover_empty(const T6NativePair *known) {
    T6NativePair fresh;T6U32 i,busy=0,tx_count=0,rx_count=0,tx_states=0,rx_states=0;T6I32 result;
    if(!known)return T6_ERR_ARGUMENT;
    if(t6_gate_phase()!=T6_GATE_WAIT)return T6_ERR_STATE;
    result=t6_native_accepted_pair(known->root,known->child,&fresh);
    if(result!=T6_OK)return result;
    for(i=0;i<sizeof(fresh);++i)
        if(((const T6U8 *)&fresh)[i]!=((const T6U8 *)known)[i])return T6_ERR_STATE;
    for(i=0;i<T6_NATIVE_TX_SLOTS;++i) {
        T6U32 tx=*(volatile T6U32 *)(fresh.pool+8+4*i);
        T6U32 rx=*(volatile T6U32 *)(fresh.pool+0x12C8u+4*i);
        if(tx>1 || rx>1)return T6_ERR_STATE;
        busy|=tx|rx;
        if(tx) {
            T6U32 s=*(volatile T6U32 *)(fresh.pool+0xF8u+0x4Cu*i+8u);
            ++tx_count;tx_states|=s<31u?1u<<s:0x80000000u;
        }
        if(rx) {
            T6U32 s=*(volatile T6U32 *)(fresh.pool+0x13B8u+0x44u*i+8u);
            ++rx_count;rx_states|=s<31u?1u<<s:0x80000000u;
        }
    }
    t6_drain_tx=tx_count;t6_drain_rx=rx_count;
    t6_drain_tx_states=tx_states;t6_drain_rx_states=rx_states;
    return busy?T6_IGNORED:T6_OK;
}
