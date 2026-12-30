#ifndef T6_PRIVATE_TRANSPORT_H
#define T6_PRIVATE_TRANSPORT_H
#include "protocol.h"

#define T6_NATIVE_MAX_PAYLOAD 1024u
#define T6_NATIVE_ENVELOPE 32u
enum T6TransportMode { T6_TRANSPORT_MAIN = 0, T6_TRANSPORT_HOLD = 1, T6_TRANSPORT_PRIVATE = 2, T6_TRANSPORT_DRAIN = 3 };

/* MAIN preserves native wire bytes. PRIVATE admits only the selected MAC,
 * current full nonce and current match epoch. HOLD suppresses native I/O.
 * DRAIN suppresses sends and discards a bounded number of old native socket
 * datagrams, without exposing them as new game messages. The separate control
 * channel imports are unaffected. Use only after bilateral native acceptance.
 * This does not classify native queued-message creation generations: the
 * adapter must establish that boundary before enabling PRIVATE.
 */
T6I32 t6_transport_config(T6U32 mode, const T6U8 local[6], const T6U8 peer[6],
                         const T6U8 token[16], T6U32 epoch);
T6I32 t6_native_send_o32(T6I32 id, const T6U8 destination[6], T6U32 port,
                       const T6U8 *data, T6U32 length, T6U32 timeout, T6U32 nonblock);
T6I32 t6_native_recv_o32(T6I32 id, T6U8 sender[6], T6U16 *port, T6U8 *data,
                       T6U32 *length, T6U32 timeout, T6U32 nonblock);
T6I32 t6_native_create_o32(const T6U8 local[6], T6U32 port, T6U32 capacity, T6U32 flags);

/* Implemented by network_abi.S. PSP imports use EABI32, whereas the new C
 * code uses O32 internally. Seven-argument calls require these bridges.
 */
T6I32 t6_psp_pdp_send(T6I32 id, const T6U8 destination[6], T6U32 port,
                    const T6U8 *data, T6U32 length, T6U32 timeout, T6U32 nonblock);
T6I32 t6_psp_pdp_recv(T6I32 id, T6U8 sender[6], T6U16 *port, T6U8 *data,
                    T6U32 *length, T6U32 timeout, T6U32 nonblock);
T6I32 t6_psp_pdp_create(const T6U8 local[6], T6U32 port, T6U32 capacity, T6U32 flags);
#endif
