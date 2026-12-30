#ifndef T6_NATIVE_MEMBERSHIP_H
#define T6_NATIVE_MEMBERSHIP_H
#include "runtime.h"
/* Observe current SDK membership, not the native connection's cached count.
 * The buffer is bounded and sampling is serialized across yielding imports.
 * Failed or changing snapshots leave the caller's output unchanged. A null
 * peer is allowed for discovery observation and can never set peer_ready.
 */
T6I32 t6_membership_observe(const T6U8 local[6],const T6U8 peer[6],
                           T6RuntimeObservation *out);
#endif
