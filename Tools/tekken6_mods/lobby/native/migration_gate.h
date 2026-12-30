#ifndef T6_MIGRATION_GATE_H
#define T6_MIGRATION_GATE_H
#include "protocol.h"
enum T6GatePhase { T6_GATE_IDLE=0, T6_GATE_WAIT, T6_GATE_MOVING,
                   T6_GATE_READY, T6_GATE_PRIVATE, T6_GATE_RETURN };
/* Controller arms WAIT after a native accepted pair is validated, MOVING
 * before intentional disconnect, and READY only after both private barriers.
 * These gates are not a controller or an installed ISO patch themselves.
 */
T6I32 t6_gate_arm(T6U32 child);
T6I32 t6_gate_moving(T6U32 child);
T6I32 t6_gate_ready(T6U32 child);
T6I32 t6_gate_return(void);
T6I32 t6_gate_reset(void);
T6U32 t6_gate_phase(void);
T6U32 t6_gate_hold_tasks(void);
T6U32 t6_gate_suppress_errors(void);
T6I32 t6_gate_error(void);
T6I32 t6_setting_entry(T6U32 child);
T6I32 t6_setting_update(T6U32 child);
T6I32 t6_setting_draw(T6U32 child);
T6I32 t6_setting_exit(T6U32 child);
T6I32 t6_alive_update(T6U32 task);
T6I32 t6_matching_update(T6U32 task);
T6I32 t6_service_update(T6U32 task);
T6I32 t6_packet_frame_update(void);
#endif
