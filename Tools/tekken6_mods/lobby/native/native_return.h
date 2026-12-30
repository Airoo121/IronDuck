#ifndef T6_NATIVE_RETURN_H
#define T6_NATIVE_RETURN_H
#include "protocol.h"

enum T6ReturnState { T6_RETURN_EMPTY=0, T6_RETURN_BOUND,
                     T6_RETURN_CLEANING, T6_RETURN_PUBLISHED };
/* Bind only from the executed rematch-parent callback and the current root
 * callback. The retained references are serial-checked before each use.
 * Native Disconnecting owns full application/socket/connection destruction;
 * the controller MUST NOT also issue a preserving join while this is active.
 */
T6I32 t6_return_bind(T6U32 root,T6U32 parent);
T6I32 t6_return_begin(void);
T6I32 t6_return_update(T6U32 parent);
T6U32 t6_return_state(void);
T6I32 t6_return_forget(T6U32 root);
#endif
