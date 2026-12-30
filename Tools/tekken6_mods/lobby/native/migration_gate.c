#include "migration_gate.h"

typedef T6I32 (*NativeObjectCall)(T6U32);
typedef T6I32 (*NativeVoidCall)(void);
static volatile T6U32 phase, owned_child, entry_completed;
static volatile T6I32 error;
static T6I32 failure(T6I32 code) { error=code; return code; }
static T6U32 valid_child(T6U32 child) {
    return !(child&3u) && child>=0x08800000u && child<=0x0A000000u-120u
        && *(volatile T6U32 *)child==0x08BC0B10u;
}
static T6I32 native_call(T6U32 address,T6U32 object) {
    return ((NativeObjectCall)address)(object);
}
T6I32 t6_gate_arm(T6U32 child) {
    if (phase!=T6_GATE_IDLE || !valid_child(child)) return failure(-1);
    if (*(volatile T6U32 *)(child+104u) || *(volatile T6U32 *)(child+108u))
        return failure(-2);
    owned_child=child;entry_completed=0;error=0;phase=T6_GATE_WAIT;
    return 0;
}
T6I32 t6_gate_moving(T6U32 child) {
    if (phase!=T6_GATE_WAIT || child!=owned_child) return failure(-3);
    phase=T6_GATE_MOVING;return 0;
}
T6I32 t6_gate_ready(T6U32 child) {
    if (phase!=T6_GATE_MOVING || child!=owned_child || error) return failure(-4);
    phase=T6_GATE_READY;return 0;
}
T6I32 t6_gate_return(void) {
    if (phase!=T6_GATE_PRIVATE && phase!=T6_GATE_WAIT && phase!=T6_GATE_MOVING
        && phase!=T6_GATE_READY) return failure(-5);
    phase=T6_GATE_RETURN;return 0;
}
T6I32 t6_gate_reset(void) {
    if (owned_child) return failure(-6);
    phase=T6_GATE_IDLE;entry_completed=0;error=0;return 0;
}
T6U32 t6_gate_phase(void) { return phase; }
T6I32 t6_gate_error(void) { return error; }
T6U32 t6_gate_hold_tasks(void) {
    return (error && phase!=T6_GATE_IDLE) || phase==T6_GATE_MOVING || phase==T6_GATE_READY
        || phase==T6_GATE_RETURN;
}
T6U32 t6_gate_suppress_errors(void) {
    return phase==T6_GATE_MOVING || phase==T6_GATE_READY || phase==T6_GATE_RETURN;
}
T6I32 t6_setting_entry(T6U32 child) {
    if (child==owned_child) return 0;
    return native_call(0x08A0BDA0u,child);
}
T6I32 t6_setting_update(T6U32 child) {
    if (child==owned_child) {
        if (error || phase==T6_GATE_WAIT || phase==T6_GATE_MOVING || phase==T6_GATE_RETURN)
            return 0;
        if (phase==T6_GATE_READY && !entry_completed) {
            if (!valid_child(child)) return failure(-7);
            /* Publish completion only after original entry created UI/service.
             * Update/draw must never see uninitialized constructor counters.
             */
            (void)native_call(0x08A0BDA0u,child);
            if (!*(volatile T6U32 *)(child+104u)) return failure(-8);
            entry_completed=1;phase=T6_GATE_PRIVATE;
            return 0;
        }
    }
    return native_call(0x08A10368u,child);
}
T6I32 t6_setting_draw(T6U32 child) {
    if (child==owned_child && !entry_completed) return 0;
    return native_call(0x08A0A5D8u,child);
}
T6I32 t6_setting_exit(T6U32 child) {
    T6I32 result=native_call(0x08A0A76Cu,child);
    if (child==owned_child) {
        owned_child=0;entry_completed=0;
        /* A normal child exit proceeds to the native match and retains the
         * private phase. Abort/return retains its guard until fresh main entry.
         */
    }
    return result;
}
T6I32 t6_alive_update(T6U32 task) {
    return t6_gate_hold_tasks()?0:native_call(0x08A0054Cu,task);
}
T6I32 t6_matching_update(T6U32 task) {
    return t6_gate_hold_tasks()?0:native_call(0x08A01E98u,task);
}
T6I32 t6_service_update(T6U32 task) {
    return t6_gate_hold_tasks()?0:native_call(0x08A02390u,task);
}
T6I32 t6_packet_frame_update(void) {
    /* WAIT holds only the unentered Setting UI. The native lobby tasks must
     * keep processing received messages and acknowledgements; freezing their
     * consumers leaves RX state1 allocated forever and prevents quiescence.
     * MOVING freezes both task updates and native packet dispatch. */
    if(phase==T6_GATE_WAIT && !error)return ((NativeVoidCall)0x089BC078u)();
    return t6_gate_hold_tasks()?0:((NativeVoidCall)0x089BC078u)();
}
