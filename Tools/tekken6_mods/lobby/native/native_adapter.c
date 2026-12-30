#include "native_adapter.h"
#include "native_ownership.h"
#include "native_membership.h"
#include "native_connection.h"
#include "native_return.h"
#include "native_initial_return.h"
#include "migration_gate.h"
#include "control_channel.h"
#include "transport.h"
#include "queue_guard.h"
extern T6I32 t6_native_handover_empty(const T6NativePair *known);
extern volatile T6U32 t6_drain_tx,t6_drain_rx,t6_drain_tx_states,t6_drain_rx_states;
typedef T6I32 (*ObjectCall)(T6U32);
typedef T6U32 (*TimeCall)(void);
typedef T6I32 (*TickCall)(T6U8 *);
#define WOULD_BLOCK ((T6I32)0x80410709u)
static T6Runtime runtime;
static T6NativePair accepted;
static T6U32 root_cache,root_serial,busy,initializing,setting_gone,cancelled;
static T6U32 rematch_parent,rematch_serial,rematch_root,rematch_hold,rematch_released,full_return;
static T6U32 bound_pool,last_epoch,nonce_counter,cleanup_stage,cleanup_operation;
static T6U32 match_released,initial_draining;
static T6U32 failure_stage;
static T6I32 last_return_result;
volatile T6AdapterRecord t6_adapter_record __attribute__((section(".adapter_record")));
static T6RuntimeObservation cached_observation;
static T6U32 sample_valid,sample_at;
static T6U32 word(T6U32 a) {return *(volatile T6U32 *)a;}
static T6U32 range(T6U32 a,T6U32 n) {return !(a&3u)&&a>=0x08800000u&&a<=0x0A000000u-n;}
static T6U32 same(const T6U8 *a,const T6U8 *b,T6U32 n) {
    while(n--)if(*a++!=*b++)return 0;return 1;
}
static void copy(T6U8 *a,const T6U8 *b,T6U32 n) {while(n--)*a++=*b++;}
static void record(T6U32 now,T6I32 code,const T6RuntimeObservation *o,T6I32 sampled) {
    T6U32 i,next,values[8];
    t6_adapter_record.magic=0x41523654u;t6_adapter_record.version=3;
    t6_adapter_record.tick_result=code;t6_adapter_record.lifecycle=runtime.lifecycle;
    t6_adapter_record.protocol_state=runtime.coordinator.state;
    t6_adapter_record.gate_phase=t6_gate_phase();t6_adapter_record.match_id=runtime.coordinator.match_id;
    t6_adapter_record.operation=runtime.coordinator.operation;
    t6_adapter_record.pending_kind=runtime.pending_valid?runtime.pending.kind:0;
    t6_adapter_record.failure=runtime.failure;t6_adapter_record.full_return=full_return;
    t6_adapter_record.rematch_hold=rematch_hold;t6_adapter_record.root=root_cache;
    t6_adapter_record.rematch_parent=rematch_parent;t6_adapter_record.last_time=now;
    t6_adapter_record.failure_stage=failure_stage;t6_adapter_record.drain_tx=t6_drain_tx;
    t6_adapter_record.drain_rx=t6_drain_rx;t6_adapter_record.drain_tx_states=t6_drain_tx_states;
    t6_adapter_record.drain_rx_states=t6_drain_rx_states;t6_adapter_record.return_state=t6_return_state();
    t6_adapter_record.gate_error=t6_gate_error();t6_adapter_record.control_socket=t6_control_socket();
    t6_adapter_record.match_released=match_released;t6_adapter_record.setting_gone=setting_gone;
    t6_adapter_record.pending_packet=runtime.pending_valid&&runtime.pending.kind==T6_ACT_SEND?runtime.pending.packet[5]:0;
    t6_adapter_record.last_return_result=last_return_result;
    for(i=0;i<8;++i)t6_adapter_record.main_group[i]=accepted.main_group[i];
    if(o) {
        t6_adapter_record.sdk_result=sampled;t6_adapter_record.sdk_connected=o->connected;
        t6_adapter_record.member_count=o->member_count;t6_adapter_record.peer_ready=o->peer_ready;
        for(i=0;i<8;++i)t6_adapter_record.actual_group[i]=o->group[i];
    }
    values[0]=now;values[1]=runtime.lifecycle;values[2]=runtime.coordinator.state;
    values[3]=t6_adapter_record.gate_phase;values[4]=runtime.coordinator.operation;
    values[5]=runtime.coordinator.match_id;values[6]=t6_adapter_record.pending_kind;
    values[7]=(T6U32)runtime.failure;
    next=t6_adapter_record.event_next;
    if(t6_adapter_record.event_count) {
        T6U32 last=(next+T6_ADAPTER_EVENTS-1u)%T6_ADAPTER_EVENTS,changed=0;
        for(i=1;i<8;++i)changed|=values[i]^t6_adapter_record.events[last][i];
        if(!changed)return;
    }
    for(i=0;i<8;++i)t6_adapter_record.events[next][i]=values[i];
    t6_adapter_record.event_next=(next+1u)%T6_ADAPTER_EVENTS;
    if(t6_adapter_record.event_count<T6_ADAPTER_EVENTS)++t6_adapter_record.event_count;
}
static T6U32 current_root(void) {
    return range(root_cache,180)&&word(root_cache)==0x08BBFF48u&&word(root_cache+16)==root_serial;
}
static T6U32 initial_owned(void) {
    return current_root()&&root_cache==accepted.root&&root_serial==accepted.root_serial
        &&range(accepted.lobby,608)&&range(accepted.child,120)
        &&word(accepted.lobby)==0x08BC0310u&&word(accepted.child)==0x08BC0B10u
        &&word(root_cache+152)==accepted.lobby&&word(root_cache+156)==accepted.lobby_serial
        &&word(accepted.lobby+16)==accepted.lobby_serial&&word(accepted.child+16)==accepted.child_serial
        &&word(accepted.lobby+600)==accepted.child&&word(accepted.lobby+604)==accepted.child_serial
        &&word(root_cache+132)==accepted.context&&word(accepted.lobby+96)==accepted.context
        &&word(accepted.child+96)==accepted.lobby;
}
static T6U32 rematch_owned(void) {
    return current_root()&&root_cache==rematch_root&&range(rematch_parent,360)
        &&word(rematch_parent)==0x08BC1558u&&word(rematch_parent+16)==rematch_serial
        &&word(root_cache+152)==rematch_parent&&word(root_cache+156)==rematch_serial
        &&word(root_cache+132)==word(rematch_parent+96)&&range(word(rematch_parent+96),12)
        &&word(rematch_parent+356)==0x08BC168Cu;
}
static T6U32 pool_now(void) {
    T6U32 manager=word(0x08C19D7Cu),core,tx,rx,pool;
    if(!range(manager,12)||word(0x08C19D78u)!=1)return 0;
    core=word(manager+8);if(!range(core,152))return 0;
    pool=word(core+120);tx=word(core+16);rx=word(core+68);
    if(!range(pool,T6_NATIVE_POOL_BYTES)||word(pool)!=0x08BB87C0u
       ||!range(tx,64)||!range(rx,64)||word(tx)!=0x08BB88B0u||word(rx)!=0x08BB8AF8u
       ||word(tx+8)!=1||word(rx+8)!=1||word(tx+12)||word(rx+12))return 0;
    return pool;
}
static T6I32 rematch_empty(void) {
    T6U32 i,pool;
    if(!rematch_hold||!rematch_owned()||word(rematch_parent+328)!=6||word(rematch_parent+348))return T6_ERR_STATE;
    pool=pool_now();if(!pool||pool!=bound_pool)return T6_ERR_STATE;
    for(i=0;i<60;++i) {
        T6U32 tx=word(pool+8+4*i),rx=word(pool+0x12C8u+4*i);
        if(tx>1||rx>1)return T6_ERR_STATE;
        if(tx||rx)return T6_PORT_RETRY;
    }
    return T6_OK;
}
T6Runtime *t6_adapter_runtime(void) {return &runtime;}
T6I32 t6_adapter_accept(T6U32 root,T6U32 child,const T6U8 nonce[16],T6U32 now) {
    T6NativePair pair,fresh;T6I32 code;
    if(initializing||busy||!nonce||!current_root()||root!=root_cache
       ||(runtime.lifecycle!=T6_RUNTIME_EMPTY&&runtime.lifecycle!=T6_RUNTIME_COMPLETE))return T6_ERR_STATE;
    initializing=1;
    code=t6_native_accepted_pair(root,child,&pair);if(code!=0)goto done;
    code=t6_control_open(pair.local);if(code!=0)goto done;
    code=t6_connection_bind(pair.connection);if(code!=0)goto close;
    code=t6_native_accepted_pair(root,child,&fresh);
    if(code!=0||!same((T6U8 *)&pair,(T6U8 *)&fresh,sizeof(pair))) {code=T6_ERR_STATE;goto close;}
    code=t6_queue_bind(pair.pool);if(code!=0)goto close;
    copy((T6U8 *)&accepted,(T6U8 *)&pair,sizeof(pair));bound_pool=pair.pool;
    setting_gone=cancelled=rematch_hold=rematch_released=full_return=cleanup_stage=match_released=0;
    failure_stage=initial_draining=0;last_return_result=0;
    sample_valid=0;
    rematch_parent=rematch_serial=rematch_root=0;last_epoch=0;
    code=t6_runtime_bind(&runtime,child,pair.local,pair.peer,pair.main_group,pair.main_length,nonce,now);
    goto done;
close:(void)t6_control_close();
done:initializing=0;t6_adapter_record.pair_result=code;record(now,code,0,0);return code;
}
T6I32 t6_port_send(const T6Action *action) {
    T6I32 code;T6U32 kind;
    if(!action||action->kind!=T6_ACT_SEND)return T6_ERR_ARGUMENT;
    kind=action->packet[5];
    /* Both peers drain original invitation ACKs BEFORE a final control
     * barrier. Waiting only at disconnect would strand a peer in the old room.
     */
    if(t6_gate_phase()==T6_GATE_WAIT && (kind==T6_ACK||kind==T6_COMMIT||kind==T6_COMMIT_ACK)) {
        code=t6_native_handover_empty(&accepted);if(code<0)return code;
        if(!initial_draining) {
            /* The control session proves both native invitations accepted.
             * Retire old lobby TX via native cancelled-state processing, and
             * stop allocating new RX while ordinary inbox consumers finish.
             * No node is freed here, and control-port traffic stays live. */
            code=t6_queue_drain(1);if(code!=0)return code;
            code=t6_transport_config(T6_TRANSPORT_DRAIN,0,0,0,0);if(code!=0)return code;
            initial_draining=1;return T6_PORT_DRAIN;
        }
        if(code!=0)return T6_PORT_DRAIN;
    }
    if(rematch_hold&&(kind==T6_REMATCH||kind==T6_REMATCH_ACK)) {
        code=rematch_empty();if(code!=0)return code==T6_PORT_RETRY?T6_PORT_DRAIN:code;
    }
    code=t6_control_send(action);return code==WOULD_BLOCK?T6_PORT_RETRY:code;
}
T6I32 t6_port_hold(T6Runtime *r,T6U32 reason) {
    T6U32 phase;
    if(r!=&runtime)return T6_ERR_ARGUMENT;
    phase=t6_gate_phase();
    if(phase==T6_GATE_IDLE) {
        if(!initial_owned())return T6_ERR_STATE;
        return t6_gate_arm(accepted.child);
    }
    if(reason==T6_REASON_NONE)return T6_OK;
    if(t6_transport_config(T6_TRANSPORT_HOLD,0,0,0,0)!=0)return T6_ERR_STATE;
    if(phase!=T6_GATE_RETURN)return t6_gate_return();
    return T6_OK;
}
T6I32 t6_port_disconnect(T6Runtime *r,T6U32 operation) {
    T6I32 code;
    if(r!=&runtime)return T6_ERR_ARGUMENT;
    if(r->coordinator.state==T6_RETURN_DISCONNECT && setting_gone && match_released) {
        /* A crashed guest process cannot run ISO cleanup. In-fight native
         * abort still needs a separately verified route; never manipulate an
         * unrelated fight/menu allocation in its place. */
        if(!rematch_owned())return T6_PORT_RETRY;
        code=t6_control_close();if(code!=0)return code;
        code=t6_return_begin();if(code!=0)return code;
        full_return=1;return T6_OK;
    }
    if(r->coordinator.state==T6_DISCONNECTING && t6_gate_phase()==T6_GATE_WAIT) {
        code=t6_native_handover_empty(&accepted);if(code!=0)return code;
        code=t6_transport_config(T6_TRANSPORT_HOLD,0,0,0,0);if(code!=0)return code;
        code=t6_queue_advance();if(code!=0)return code;
        code=t6_gate_moving(accepted.child);if(code!=0)return code;
    }
    return t6_connection_disconnect(operation);
}
T6I32 t6_port_join(T6Runtime *r,const T6U8 group[8],T6U32 length,T6U32 operation) {
    if(r!=&runtime)return T6_ERR_ARGUMENT;
    if(full_return) {
        if(length!=accepted.main_length||!same(group,accepted.main_group,8))return T6_ERR_ARGUMENT;
        /* The original fresh BattleLobby drives SDK connect after the full
         * native cleanup. Arm the runtime callback only after publication.
         * No low-level join may race the destructive native teardown. */
        return t6_return_state()==T6_RETURN_PUBLISHED?T6_OK:T6_PORT_RETRY;
    }
    return t6_connection_join(group,length,operation);
}
T6I32 t6_port_start(T6Runtime *r,T6U32 epoch) {
    T6I32 code;
    if(r!=&runtime||epoch!=r->coordinator.match_id)return T6_ERR_ARGUMENT;
    if(!initial_owned()||t6_gate_phase()!=T6_GATE_MOVING||pool_now()!=bound_pool)return T6_ERR_STATE;
    code=t6_queue_advance();if(code!=0)return code;
    code=t6_queue_drain(0);if(code!=0)return code;
    /* Coordinator match0 is the first fight; native envelopes reserve wire
     * epoch0 as invalid. Keep the two domains explicit on every release. */
    code=t6_transport_config(T6_TRANSPORT_PRIVATE,accepted.local,accepted.peer,r->coordinator.token,epoch+1u);
    if(code!=0)return code;
    code=t6_gate_ready(accepted.child);if(code==0){last_epoch=epoch;match_released=1;}return code;
}
T6I32 t6_port_rematch(T6Runtime *r,T6U32 epoch) {
    T6I32 code;
    if(r!=&runtime||epoch!=r->coordinator.match_id)return T6_ERR_ARGUMENT;
    if(!rematch_hold)return epoch==last_epoch?T6_OK:T6_ERR_STATE;
    code=rematch_empty();if(code!=0)return code;
    code=t6_transport_config(T6_TRANSPORT_HOLD,0,0,0,0);if(code!=0)return code;
    code=t6_queue_advance();if(code!=0)return code;
    code=t6_transport_config(T6_TRANSPORT_PRIVATE,accepted.local,accepted.peer,r->coordinator.token,epoch+1u);
    if(code!=0)return code;
    last_epoch=epoch;rematch_hold=0;rematch_released=1;return T6_OK;
}
static T6I32 main_proof(void) {
    T6RuntimeObservation o;T6I32 code=t6_membership_observe(accepted.local,0,&o);
    if(code!=0)return code;
    return o.connected==1&&o.group_length==accepted.main_length&&same(o.group,accepted.main_group,8)?T6_OK:T6_PORT_RETRY;
}
T6I32 t6_port_main(T6Runtime *r,T6U32 reason) {
    T6I32 code;(void)reason;
    if(r!=&runtime)return T6_ERR_ARGUMENT;
    code=main_proof();if(code!=0)return code;
    if(!full_return && (t6_gate_phase()!=T6_GATE_PRIVATE || runtime.callback_kind)) {
        if(!cancelled) {
            code=t6_initial_return_cancel(&accepted);if(code!=0)return code;
            cancelled=1;return T6_PORT_RETRY;
        }
        code=t6_initial_return_detached(&accepted);if(code!=0)return code;
    } else if(t6_return_state()!=T6_RETURN_PUBLISHED)return T6_PORT_RETRY;
    code=t6_control_close();if(code!=0)return code;
    code=t6_queue_drain(0);if(code!=0)return code;
    code=t6_gate_reset();if(code!=0)return code;
    code=t6_transport_config(T6_TRANSPORT_MAIN,0,0,0,0);if(code!=0)return code;
    (void)t6_return_forget(rematch_root);
    rematch_hold=full_return=0;return T6_OK;
}
T6I32 t6_port_offline(T6Runtime *r,T6I32 failure) {
    T6ConnectionObservation o;T6I32 code;(void)failure;
    if(r!=&runtime)return T6_ERR_ARGUMENT;
    if(setting_gone && match_released) {
        if(full_return&&t6_return_state()==T6_RETURN_PUBLISHED)return t6_port_main(r,0);
        if(!rematch_owned())return T6_PORT_RETRY;
        if(!full_return) {
            code=t6_control_close();if(code!=0)return code;
            code=t6_return_begin();if(code!=0)return code;
            full_return=1;
        }
        return t6_return_state()==T6_RETURN_PUBLISHED? t6_port_main(r,0):T6_PORT_RETRY;
    }
    if(main_proof()==0)return t6_port_main(r,0);
    code=t6_connection_observe(&o);if(code!=0)return code;
    if(!cleanup_stage) {
        cleanup_operation=r->coordinator.operation+1u;
        if(!cleanup_operation||cleanup_operation==0xffffffffu)return T6_ERR_STATE;
        code=t6_connection_disconnect(cleanup_operation);if(code!=0)return code;
        cleanup_stage=1;return T6_PORT_RETRY;
    }
    if(cleanup_stage==1) {
        if(o.connected!=0)return T6_PORT_RETRY;
        code=t6_connection_join(accepted.main_group,accepted.main_length,cleanup_operation+1u);
        if(code!=0)return code;cleanup_stage=2;return T6_PORT_RETRY;
    }
    return main_proof()==0?t6_port_main(r,0):T6_PORT_RETRY;
}
T6I32 t6_port_reject(T6Runtime *r,const T6U8 peer[6]) {
    if(r!=&runtime||!peer)return T6_ERR_ARGUMENT;
    /* Transport already admits only the selected MAC/token. Stock servers
     * offer no ISO-side kick operation; coordinator returns on extra members.
     */
    return T6_OK;
}
T6I32 t6_adapter_tick(T6U32 now) {
    T6RuntimeObservation o;T6ConnectionObservation c;T6I32 code,sampled;T6U32 i;
    if(busy||initializing)return T6_IGNORED;
    if(runtime.lifecycle!=T6_RUNTIME_RUNNING&&runtime.lifecycle!=T6_RUNTIME_CLEANUP)return T6_IGNORED;
    busy=1;
    if(runtime.lifecycle==T6_RUNTIME_RUNNING && t6_control_socket()>0) {
        code=t6_control_poll(&runtime.coordinator,now);
        if(code<0){failure_stage=1;(void)t6_runtime_abort(&runtime,code,now);}
    }
    for(i=0;i<sizeof(o);++i)((T6U8 *)&o)[i]=0;o.connected=-1;
    if(!full_return) {
        code=t6_connection_observe(&c);
        if(code==0) {
            o.connected=c.connected;o.group_length=c.group_length;copy(o.group,c.group,8);
        }
    }
    /* Native full cleanup proves SDK-disconnected/old-connection-destroyed
     * before publishing a fresh lobby. That lobby can reconnect between two
     * controller ticks, so deliver the tagged old completion before sampling
     * the new connected object. Never manufacture it from a requested name. */
    if(full_return&&runtime.callback_kind==T6_ACT_DISCONNECT) {
        /* An early SDK disconnect is not proof that the original scheduler
         * stopped its application, destroyed its connection, and selected
         * fresh lobby initialization. Wait for the owned terminal proof. */
        if(t6_return_state()==T6_RETURN_PUBLISHED){o.connected=0;sampled=0;}
        else {o.connected=-1;sampled=T6_IGNORED;}
    } else if(sample_valid && t6_gate_phase()==T6_GATE_PRIVATE && !rematch_hold && !runtime.callback_kind
              && (runtime.coordinator.state==T6_ACTIVE || runtime.coordinator.state==T6_RESULTS)
              && (T6I32)(now-sample_at)<100000) {
        copy((T6U8 *)&o,(const T6U8 *)&cached_observation,sizeof(o));sampled=0;
    } else {
        sampled=t6_membership_observe(accepted.local,accepted.peer,&o);
        sample_valid=sampled==0;
        if(sample_valid) {copy((T6U8 *)&cached_observation,(T6U8 *)&o,sizeof(o));sample_at=now;}
    }
    if(sampled<0 && !full_return && runtime.lifecycle==T6_RUNTIME_RUNNING) {
        failure_stage=2;(void)t6_runtime_abort(&runtime,sampled,now);
    }
    code=t6_runtime_step(&runtime,&o,now);
    if(code<0&&!failure_stage)failure_stage=3;
    busy=0;record(now,code,&o,sampled);return code;
}
T6I32 t6_adapter_root_update(T6U32 root) {
    ++t6_adapter_record.root_updates;
    if(range(root,180)&&word(root)==0x08BBFF48u) {root_cache=root;root_serial=word(root+16);}
    else root_cache=root_serial=0;
    record(((TimeCall)0x08B88EC0u)(),0,0,0);
    return ((ObjectCall)0x08A072D8u)(root);
}
T6I32 t6_adapter_setting_entry(T6U32 child) {
    T6U8 nonce[16];T6U32 i;T6I32 code;
    ++t6_adapter_record.setting_entries;
    if(current_root()&&(runtime.lifecycle==T6_RUNTIME_EMPTY||runtime.lifecycle==T6_RUNTIME_COMPLETE)) {
        code=((TickCall)0x08B892C0u)(nonce);
        if(code==0) {
            for(i=0;i<6;++i)nonce[8+i]=*(volatile T6U8 *)(0x08C19D54u+i);
            ++nonce_counter;nonce[14]=(T6U8)nonce_counter;nonce[15]=(T6U8)(nonce_counter>>8);
            code=t6_adapter_accept(root_cache,child,nonce,((TimeCall)0x08B88EC0u)());
            if(code==0||runtime.lifecycle==T6_RUNTIME_CLEANUP)return 0;
        }
    }
    return ((ObjectCall)0x08A0BDA0u)(child);
}
T6I32 t6_adapter_setting_exit(T6U32 child) {
    T6U32 ours=child==accepted.child&&range(child,120)&&word(child+16)==accepted.child_serial;
    ++t6_adapter_record.setting_exits;
    T6I32 code=t6_setting_exit(child);if(ours)setting_gone=1;return code;
}
T6I32 t6_adapter_rematch_update(T6U32 parent) {
    T6I32 code;T6U32 desired,now=((TimeCall)0x08B88EC0u)();
    ++t6_adapter_record.rematch_updates;
    if(runtime.lifecycle!=T6_RUNTIME_RUNNING&&runtime.lifecycle!=T6_RUNTIME_CLEANUP)
        return ((ObjectCall)0x08A11388u)(parent);
    if(current_root()&&range(parent,360)&&word(parent)==0x08BC1558u
       &&word(root_cache+152)==parent&&word(root_cache+156)==word(parent+16)) {
        if(rematch_parent!=parent||rematch_serial!=word(parent+16)) {
            rematch_root=root_cache;rematch_parent=parent;rematch_serial=word(parent+16);
            rematch_released=0;
            code=t6_return_bind(root_cache,parent);if(code!=0)return code;
            if(runtime.coordinator.state==T6_ACTIVE)(void)t6_runtime_finished(&runtime,now);
        }
    }
    if(!rematch_owned())return T6_ERR_STATE;
    if(full_return){last_return_result=t6_return_update(parent);return last_return_result;}
    desired=word(parent+328);
    if(desired==12) {
        if(runtime.coordinator.state==T6_RESULTS)(void)t6_runtime_leave(&runtime,now);
        return 0;
    }
    if(desired==6&&!word(parent+348)&&!rematch_released) {
        rematch_hold=1;
        if(runtime.coordinator.state==T6_RESULTS&&!runtime.coordinator.local_rematch)
            (void)t6_runtime_rematch(&runtime,now);
        return 0;
    }
    if(rematch_hold)return 0;
    return ((ObjectCall)0x08A11388u)(parent);
}
static T6I32 destructor(T6U32 root,T6U32 function) {
    ++t6_adapter_record.destructors;
    if(root_cache==root)root_cache=root_serial=0;
    (void)t6_return_forget(root);
    if(rematch_root==root)rematch_parent=rematch_serial=rematch_root=0;
    return ((ObjectCall)function)(root);
}
T6I32 t6_adapter_root_destructor_a(T6U32 root) {return destructor(root,0x08A071E8u);}
T6I32 t6_adapter_root_destructor_b(T6U32 root) {return destructor(root,0x08A07260u);}
T6I32 t6_adapter_adhoc_term(void) {
    T6I32 code=t6_control_adhoc_term();
    /* An automatic native network-error exit can bypass the rematch parent.
     * Successful global termination proves the old PDP sockets are gone.
     * Retire this session before a fresh lobby can reuse their descriptor IDs.
     * Keep the existing full-return protocol until its own terminal proof.
     * A still-owned Setting is never released by this path.
     */
    if(code==0 && !full_return && match_released && setting_gone
       && (runtime.lifecycle==T6_RUNTIME_RUNNING || runtime.lifecycle==T6_RUNTIME_CLEANUP
           || runtime.lifecycle==T6_RUNTIME_FAILED) && t6_gate_reset()==0) {
        (void)t6_transport_config(T6_TRANSPORT_MAIN,0,0,0,0);
        (void)t6_queue_drain(0);
        runtime.failure=T6_ERR_STATE;runtime.lifecycle=T6_RUNTIME_COMPLETE;
        runtime.child=runtime.pending_valid=runtime.callback_kind=runtime.waiting_invite=0;
        rematch_hold=0;sample_valid=0;failure_stage=4;
    }
    return code;
}
T6I32 t6_adapter_frame(void) {
    T6U32 now=((TimeCall)0x08B88EC0u)();
    ++t6_adapter_record.frames;
    if(runtime.lifecycle==T6_RUNTIME_RUNNING||runtime.lifecycle==T6_RUNTIME_CLEANUP)
        (void)t6_adapter_tick(now);
    else record(now,0,0,0);
    return t6_packet_frame_update();
}
T6I32 t6_adapter_pool_created(T6U32 core,T6U32 pool) {
    T6U32 manager=word(0x08C19D7Cu);T6I32 code;
    if(!range(manager,12)||word(manager+8)!=core||!range(core,152)
       ||word(core+120)!=pool||!range(pool,T6_NATIVE_POOL_BYTES)||word(pool)!=0x08BB87C0u)return T6_ERR_STATE;
    code=t6_queue_bind(pool);if(code!=0)return code;bound_pool=pool;
    if(runtime.lifecycle==T6_RUNTIME_RUNNING&&runtime.coordinator.state>=T6_PROBING
       &&runtime.coordinator.state<=T6_RESULTS)return t6_queue_advance();
    return T6_OK;
}
/* A held rematch Preparing boundary also needs native message consumers to
 * finish old replies. Its new Preparing child stays held separately. The
 * migration gate still stops every task during SDK moves and full return. */
T6I32 t6_adapter_alive(T6U32 task) {return t6_alive_update(task);}
T6I32 t6_adapter_matching(T6U32 task) {return t6_matching_update(task);}
T6I32 t6_adapter_service(T6U32 task) {return t6_service_update(task);}
