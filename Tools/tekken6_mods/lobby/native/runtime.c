#include "runtime.h"

static T6U32 due(T6U32 now,T6U32 when) { return (T6I32)(now-when)>=0; }
static void zero_bytes(void *out,T6U32 size) {
    T6U8 *p=(T6U8 *)out;while(size--)*p++=0;
}
static T6I32 order(const T6U8 *a,const T6U8 *b,T6U32 size) {
    T6U32 i;for(i=0;i<size;++i)if(a[i]!=b[i])return a[i]<b[i]?-1:1;
    return 0;
}
static T6I32 clock_update(T6Runtime *r,T6U32 now) {
    if(!r)return T6_ERR_ARGUMENT;
    if(r->has_now && (T6I32)(now-r->now)<0)return T6_ERR_CLOCK;
    r->now=now;r->has_now=1;return 0;
}
T6U32 t6_runtime_size(void) { return sizeof(T6Runtime); }
T6I32 t6_runtime_abort(T6Runtime *r,T6I32 error,T6U32 now) {
    T6I32 result=clock_update(r,now);
    if(result<0)return result;
    if(r->lifecycle==T6_RUNTIME_CLEANUP || r->lifecycle==T6_RUNTIME_FAILED)
        return r->failure;
    if(r->lifecycle!=T6_RUNTIME_RUNNING)return T6_ERR_STATE;
    r->failure=error<0?error:T6_ERR_STATE;
    r->lifecycle=T6_RUNTIME_CLEANUP;r->pending_valid=0;
    r->callback_kind=0;r->cleanup_deadline=now+T6_RUNTIME_CLEANUP_TIMEOUT_US;
    /* No further queued SEND may block emergency cleanup. The port retains
     * the transport hold until it has safely detached the native ownership.
     */
    (void)t6_port_hold(r,T6_REASON_HANDOFF);
    return r->failure;
}
static T6I32 failed(T6Runtime *r,T6I32 result) {
    return result<0?t6_runtime_abort(r,result,r->now):result;
}
T6I32 t6_runtime_bind(T6Runtime *r,T6U32 child,const T6U8 local[6],
                     const T6U8 peer[6],const T6U8 main_group[8],
                     T6U32 main_length,const T6U8 nonce[16],T6U32 now) {
    T6I32 result;T6U32 saved_count=0,saved_next=0;
    T6Retired saved_retired[T6_RETIRED_SESSIONS];
    if(!r || !child || !nonce)return T6_ERR_ARGUMENT;
    if(r->lifecycle!=T6_RUNTIME_EMPTY && r->lifecycle!=T6_RUNTIME_COMPLETE)
        return T6_ERR_STATE;
    /* Validate before replacing an existing completed context. */
    if(!local || !peer || !main_group)return T6_ERR_ARGUMENT;
    /* Retired tokens must survive accepted matches and discovery-group
     * changes. Reinitializing the coordinator otherwise re-admits delayed
     * invitations from an earlier private session with this same identity. */
    if(r->lifecycle==T6_RUNTIME_COMPLETE && order(local,r->coordinator.local,6)==0) {
        if(r->coordinator.retired_count>T6_RETIRED_SESSIONS ||
           r->coordinator.retired_next>=T6_RETIRED_SESSIONS)return T6_ERR_ARGUMENT;
        zero_bytes(saved_retired,sizeof(saved_retired));
        saved_count=r->coordinator.retired_count;saved_next=r->coordinator.retired_next;
        if(saved_count) {
            T6U32 i;for(i=0;i<sizeof(saved_retired);++i)
                ((T6U8 *)saved_retired)[i]=((T6U8 *)r->coordinator.retired)[i];
        }
        /* A port-confirmed recovery permits another acceptance, but delayed
         * packets from the failed session must remain retired too. Normal
         * protocol return already retires its token in return_main(). */
        if(r->failure<0) {
            T6U32 i,nonzero=0;
            for(i=0;i<16;++i)nonzero|=r->coordinator.token[i];
            if(nonzero) {
                for(i=0;i<6;++i)saved_retired[saved_next].peer[i]=r->coordinator.peer[i];
                for(i=0;i<16;++i)saved_retired[saved_next].token[i]=r->coordinator.token[i];
                saved_next=(saved_next+1u)&(T6_RETIRED_SESSIONS-1u);
                if(saved_count<T6_RETIRED_SESSIONS)++saved_count;
            }
        }
    }
    result=t6_init(&r->coordinator,local,main_group,main_length,peer,1);
    if(result<0)return result;
    if(saved_count) {
        T6U32 i;for(i=0;i<sizeof(saved_retired);++i)
            ((T6U8 *)r->coordinator.retired)[i]=((T6U8 *)saved_retired)[i];
        r->coordinator.retired_count=saved_count;r->coordinator.retired_next=saved_next;
    }
    zero_bytes(&r->pending,sizeof(r->pending));
    r->child=child;r->pending_valid=r->callback_kind=0;
    r->failure=0;r->now=now;r->has_now=1;r->observed_connected=1;
    r->accepted_peer_ready=0;r->lifecycle=T6_RUNTIME_RUNNING;
    r->acceptance_deadline=now+T6_INVITE_TIMEOUT_US;
    r->waiting_invite=order(local,peer,6)>0;
    result=t6_port_hold(r,T6_REASON_NONE);
    /* Initial hold must be immediate, before the native entry allocates or
     * sends. RETRY here is not a safe way to defer an ownership claim. */
    if(result!=0)return t6_runtime_abort(r,result<0?result:T6_ERR_STATE,now);
    if(order(local,peer,6)<0)return failed(r,t6_invite(&r->coordinator,peer,nonce,now));
    return T6_OK;
}
static T6I32 apply(T6Runtime *r,const T6Action *a) {
    T6I32 result;
    switch(a->kind) {
    case T6_ACT_SEND: return t6_port_send(a);
    case T6_ACT_INVITATION:
        /* The sole known peer was validated by native acceptance at bind.
         * Control packets alone can never manufacture a menu acceptance. */
        return t6_accept(&r->coordinator,r->now);
    case T6_ACT_HOLD_MATCH: return t6_port_hold(r,a->reason);
    case T6_ACT_DISCONNECT:
        if(a->operation!=t6_operation(&r->coordinator) ||
           (r->coordinator.state!=T6_DISCONNECTING && r->coordinator.state!=T6_RETURN_DISCONNECT))return T6_OK;
        result=t6_port_disconnect(r,a->operation);
        if(result==0){r->callback_kind=T6_ACT_DISCONNECT;r->callback_operation=a->operation;}
        return result;
    case T6_ACT_JOIN:
        if(a->operation!=t6_operation(&r->coordinator) ||
           (r->coordinator.state!=T6_JOINING && r->coordinator.state!=T6_RETURN_JOIN))return T6_OK;
        result=t6_port_join(r,a->group,r->coordinator.state==T6_RETURN_JOIN?
                            r->coordinator.main_length:8u,a->operation);
        if(result==0){r->callback_kind=T6_ACT_JOIN;r->callback_operation=a->operation;}
        return result;
    case T6_ACT_START_MATCH:
        /* A valid bilateral token is necessary but the actual native peer
         * membership must also be usable before character selection resumes. */
        if(r->coordinator.state!=T6_ACTIVE || a->match_id!=r->coordinator.match_id)return T6_OK;
        return r->accepted_peer_ready?t6_port_start(r,a->match_id):T6_PORT_RETRY;
    case T6_ACT_REMATCH:
        if(r->coordinator.state!=T6_ACTIVE || a->match_id!=r->coordinator.match_id)return T6_OK;
        return r->accepted_peer_ready?t6_port_rematch(r,a->match_id):T6_PORT_RETRY;
    case T6_ACT_MAIN_READY:
        result=t6_port_main(r,a->reason);
        if(result==0){r->lifecycle=T6_RUNTIME_COMPLETE;r->child=0;r->callback_kind=0;}
        return result;
    case T6_ACT_OFFLINE:
        return t6_runtime_abort(r,T6_ERR_STATE,r->now);
    case T6_ACT_REJECT_PEER:return t6_port_reject(r,a->peer);
    default:return T6_ERR_ARGUMENT;
    }
}
static T6I32 drain(T6Runtime *r) {
    T6U32 count;
    for(count=0;count<T6_RUNTIME_ACTION_BUDGET && r->lifecycle==T6_RUNTIME_RUNNING;++count) {
        T6I32 result;
        if(!r->pending_valid) {
            result=t6_pop_action(&r->coordinator,&r->pending);
            if(result<0)return failed(r,result);
            if(!result)return T6_OK;
            r->pending_valid=1;r->pending_since=r->now;
        }
        result=apply(r,&r->pending);
        if(result<0)return failed(r,result);
        if(result==T6_PORT_RETRY || (result==T6_PORT_DRAIN && r->pending.kind==T6_ACT_SEND)) {
            T6U32 limit=r->pending.kind==T6_ACT_SEND&&result!=T6_PORT_DRAIN?
                T6_RUNTIME_SEND_TIMEOUT_US:T6_MOVE_TIMEOUT_US;
            if(due(r->now,r->pending_since+limit))return t6_runtime_abort(r,T6_ERR_STATE,r->now);
            return T6_OK;
        }
        if(result!=0)return t6_runtime_abort(r,T6_ERR_ARGUMENT,r->now);
        r->pending_valid=0;
    }
    return T6_OK;
}
T6I32 t6_runtime_receive(T6Runtime *r,const T6U8 packet[64],T6U32 size,
                        const T6U8 sender[6],T6U32 now) {
    T6I32 result=clock_update(r,now);
    if(result<0)return result;
    if(r->lifecycle!=T6_RUNTIME_RUNNING)return T6_ERR_STATE;
    result=t6_receive(&r->coordinator,packet,size,sender,now);
    if(r->coordinator.state!=T6_MAIN)r->waiting_invite=0;
    return failed(r,result);
}
T6I32 t6_runtime_step(T6Runtime *r,const T6RuntimeObservation *o,T6U32 now) {
    T6I32 result=clock_update(r,now);
    if(result<0)return result;
    if(r->lifecycle==T6_RUNTIME_CLEANUP) {
        result=t6_port_offline(r,r->failure);
        if(result==0) {
            /* Only the native port can prove cleanup, restored discovery and
             * released ownership. Keep the failure for diagnostics, but allow
             * a fresh native acceptance after that proof. Uncertain cleanup
             * below remains FAILED with its hold and child intact. */
            r->lifecycle=T6_RUNTIME_COMPLETE;r->child=0;
            r->pending_valid=r->callback_kind=r->waiting_invite=0;
            return r->failure;
        }
        if(due(now,r->cleanup_deadline)){r->lifecycle=T6_RUNTIME_FAILED;return r->failure;}
        /* Failed cleanup keeps the native adapter's hold; never blindly
         * release a possibly active UI/worker. A fresh boot may be needed. */
        return result<0?result:T6_OK;
    }
    if(r->lifecycle!=T6_RUNTIME_RUNNING)return T6_ERR_STATE;
    if(r->coordinator.state!=T6_MAIN)r->waiting_invite=0;
    if(r->waiting_invite && due(now,r->acceptance_deadline)) {
        r->waiting_invite=0;
        zero_bytes(&r->pending,sizeof(r->pending));
        r->pending.kind=T6_ACT_MAIN_READY;r->pending.reason=T6_REASON_PRIVATE_TIMEOUT;
        r->pending_valid=1;r->pending_since=now;
    }
    if(o) {
        if(o->connected < -1 || o->connected>1 || o->member_count>T6_MAX_KNOWN)
            return t6_runtime_abort(r,T6_ERR_ARGUMENT,now);
        r->accepted_peer_ready=o->connected==1 && o->peer_ready;
        if(r->callback_kind==T6_ACT_DISCONNECT && o->connected==0) {
            T6U32 operation=r->callback_operation;r->callback_kind=0;
            result=t6_disconnected(&r->coordinator,operation,now);
            if(result<0)return failed(r,result);
        } else if(r->callback_kind==T6_ACT_JOIN && o->connected==1) {
            T6U32 operation=r->callback_operation;r->callback_kind=0;
            result=t6_connected(&r->coordinator,o->group,o->group_length,operation,now);
            if(result<0)return failed(r,result);
        } else if(!r->callback_kind && o->connected==0 && r->observed_connected) {
            /* An actual disconnect before our tagged request was applied is
             * an external failure, not completion of a queued operation. */
            if(r->coordinator.state==T6_DISCONNECTING || r->coordinator.state==T6_RETURN_DISCONNECT)
                return t6_runtime_abort(r,T6_ERR_STATE,now);
            result=t6_disconnected(&r->coordinator,t6_operation(&r->coordinator),now);
            if(result<0)return failed(r,result);
        }
        if(o->connected>=0)r->observed_connected=o->connected==1;
        if(o->connected==1) {
            /* Do not release a START waiting at the head when membership
             * already requested a return behind it. */
            T6U32 old=r->coordinator.state;
            if(!r->callback_kind && old>=T6_PROBING && old<=T6_RESULTS &&
               (o->group_length!=8u || order(o->group,r->coordinator.room,8))) {
                result=t6_leave(&r->coordinator,now);
                if(result<0)return failed(r,result);
            }
            result=t6_members(&r->coordinator,&o->members[0][0],o->member_count,now);
            if(result<0)return failed(r,result);
            if(old!=r->coordinator.state && r->coordinator.state==T6_RETURN_DISCONNECT
               && r->pending_valid && (r->pending.kind==T6_ACT_START_MATCH || r->pending.kind==T6_ACT_REMATCH))
                r->pending_valid=0;
        }
    } else r->accepted_peer_ready=0;
    result=t6_tick(&r->coordinator,now);
    if(result<0)return failed(r,result);
    /* A timeout/remote leave can invalidate a previously queued start action.
     * Drop only start/rematch; ordering of SEND and disconnect stays intact. */
    if(r->coordinator.state!=T6_ACTIVE && r->pending_valid &&
       (r->pending.kind==T6_ACT_START_MATCH || r->pending.kind==T6_ACT_REMATCH))r->pending_valid=0;
    return drain(r);
}
T6I32 t6_runtime_finished(T6Runtime *r,T6U32 now) {
    T6I32 result=clock_update(r,now);if(result<0)return result;
    if(r->lifecycle!=T6_RUNTIME_RUNNING)return T6_ERR_STATE;
    return failed(r,t6_match_finished(&r->coordinator,now));
}
T6I32 t6_runtime_rematch(T6Runtime *r,T6U32 now) {
    T6I32 result=clock_update(r,now);if(result<0)return result;
    if(r->lifecycle!=T6_RUNTIME_RUNNING)return T6_ERR_STATE;
    return failed(r,t6_request_rematch(&r->coordinator,now));
}
T6I32 t6_runtime_leave(T6Runtime *r,T6U32 now) {
    T6I32 result=clock_update(r,now);if(result<0)return result;
    if(r->lifecycle!=T6_RUNTIME_RUNNING)return T6_ERR_STATE;
    return failed(r,t6_leave(&r->coordinator,now));
}
