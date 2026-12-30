#ifndef T6_NATIVE_OWNERSHIP_H
#define T6_NATIVE_OWNERSHIP_H
#include "protocol.h"
typedef struct T6NativePair {
    T6U32 root,lobby,child,context,connection,core,pool;
    T6U32 root_serial,lobby_serial,child_serial;
    T6U8 local[6],peer[6],main_group[8];
    T6U32 main_length;
} T6NativePair;
/* Read-only extraction from the exact TEST37 object layout. The caller must
 * obtain root through its executed update callback, not a RAM vtable scan.
 * Do not cache these addresses across native exits/destructors. */
T6I32 t6_native_accepted_pair(T6U32 root,T6U32 child,T6NativePair *out);
#endif
