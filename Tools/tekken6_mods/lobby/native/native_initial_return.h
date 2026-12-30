#ifndef T6_NATIVE_INITIAL_RETURN_H
#define T6_NATIVE_INITIAL_RETURN_H
#include "native_ownership.h"
/* Cancel the owned initial Setting only AFTER the preserving adapter has
 * restored the actual original discovery group. Leave all references/resources
 * to the original scheduler/exit. Never call gate_reset before detached.
 */
T6I32 t6_initial_return_cancel(const T6NativePair *known);
T6I32 t6_initial_return_detached(const T6NativePair *known);
#endif
