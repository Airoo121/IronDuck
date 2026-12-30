#ifndef T6_CONTROL_CHANNEL_H
#define T6_CONTROL_CHANNEL_H
#include "protocol.h"
#define T6_CONTROL_PORT 19374u
#define T6_CONTROL_RX_BYTES 4096u
#define T6_CONTROL_RX_BUDGET 8u
/* Separate nonblocking PDP channel. It bypasses the native payload envelope
 * so handover acknowledgements can continue in either group. The controller
 * must serialize this channel's open/close/poll calls on the guest main thread.
 */
T6I32 t6_control_open(const T6U8 local[6]);
T6I32 t6_control_close(void);
T6I32 t6_control_send(const T6Action *action);
T6I32 t6_control_poll(T6Coordinator *coordinator,T6U32 now_us);
T6I32 t6_control_socket(void);
/* Called only at original sceNetAdhocTerm call sites. Close our live socket
 * before global teardown; successful termination invalidates every PDP ID. */
T6I32 t6_control_adhoc_term(void);
#endif
