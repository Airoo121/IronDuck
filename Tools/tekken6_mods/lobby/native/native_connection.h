#ifndef T6_NATIVE_CONNECTION_H
#define T6_NATIVE_CONNECTION_H
#include "protocol.h"
typedef struct T6ConnectionObservation {
    T6I32 connected;
    T6U32 operation,completed_kind;
    T6U8 group[8];T6U32 group_length;
} T6ConnectionObservation;
/* Preserving low-level operations. They never invoke the destructive packet
 * manager/application teardown. Request while the migration gate is armed.
 * Observation reports completion once, tagged with the accepted operation.
 */
T6I32 t6_connection_bind(T6U32 connection);
T6I32 t6_connection_disconnect(T6U32 operation);
T6I32 t6_connection_join(const T6U8 group[8],T6U32 length,T6U32 operation);
T6I32 t6_connection_observe(T6ConnectionObservation *out);
#endif
