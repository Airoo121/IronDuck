#include "transport.h"
#include "queue_guard.h"

#define WOULD_BLOCK ((T6I32)0x80410709u)
#define INVALID_ARGUMENT ((T6I32)0x80410711u)
#define INVALID_LENGTH ((T6I32)0x80410705u)

typedef struct TransportState {
    T6U32 generation, mode, epoch;
    T6U8 local[6], peer[6], token[16];
} TransportState;
static volatile TransportState transport_state;

static void fence(void) {
#if defined(__mips__)
    __asm__ volatile("sync" ::: "memory");
#endif
}
static void copy(T6U8 *to, const T6U8 *from, T6U32 length) {
    T6U32 i; for (i = 0; i < length; ++i) to[i] = from[i];
}
static T6U32 equal(const T6U8 *a, const T6U8 *b, T6U32 length) {
    T6U32 i, difference = 0; for (i = 0; i < length; ++i) difference |= a[i] ^ b[i];
    return difference == 0;
}
static T6U32 valid_mac(const T6U8 *a) {
    T6U32 i, nonzero = 0, notbroadcast = 0;
    if (!a || (a[0] & 1u)) return 0;
    for (i = 0; i < 6; ++i) { nonzero |= a[i]; notbroadcast |= a[i] ^ 255u; }
    return nonzero && notbroadcast;
}
static T6U32 read32(const T6U8 *p) {
    return (T6U32)p[0] | (T6U32)p[1] << 8 | (T6U32)p[2] << 16 | (T6U32)p[3] << 24;
}
static void write32(T6U8 *p, T6U32 value) {
    T6U32 i; for (i = 0; i < 4; ++i) p[i] = (T6U8)(value >> (8 * i));
}
static T6U32 snapshot(TransportState *out) {
    T6U32 first = transport_state.generation, i;
    if (first & 1u) return 0;
    fence(); out->generation = first; out->mode = transport_state.mode; out->epoch = transport_state.epoch;
    for (i = 0; i < 6; ++i) { out->local[i] = transport_state.local[i]; out->peer[i] = transport_state.peer[i]; }
    for (i = 0; i < 16; ++i) out->token[i] = transport_state.token[i];
    fence(); return first == transport_state.generation;
}

T6I32 t6_transport_config(T6U32 mode, const T6U8 local[6], const T6U8 peer[6],
                         const T6U8 token[16], T6U32 epoch) {
    T6U32 i, nonzero = 0;
    T6U8 local_copy[6], peer_copy[6], token_copy[16];
    if (mode > T6_TRANSPORT_DRAIN) return INVALID_ARGUMENT;
    if (mode == T6_TRANSPORT_PRIVATE) {
        if (!valid_mac(local) || !valid_mac(peer) || equal(local, peer, 6) || !token || !epoch)
            return INVALID_ARGUMENT;
        for (i = 0; i < 16; ++i) nonzero |= token[i];
        if (!nonzero) return INVALID_ARGUMENT;
        copy(local_copy, local, 6); copy(peer_copy, peer, 6); copy(token_copy, token, 16);
    }
    ++transport_state.generation; fence(); transport_state.mode = T6_TRANSPORT_HOLD;
    if (mode == T6_TRANSPORT_PRIVATE) {
        for (i = 0; i < 6; ++i) { transport_state.local[i] = local_copy[i]; transport_state.peer[i] = peer_copy[i]; }
        for (i = 0; i < 16; ++i) transport_state.token[i] = token_copy[i];
        transport_state.epoch = epoch;
    }
    transport_state.mode = mode; fence(); ++transport_state.generation; fence();
    return 0;
}

T6I32 t6_native_send_o32(T6I32 id, const T6U8 destination[6], T6U32 port,
                       const T6U8 *data, T6U32 length, T6U32 timeout, T6U32 nonblock) {
    TransportState current;
    T6U8 wire[T6_NATIVE_MAX_PAYLOAD + T6_NATIVE_ENVELOPE];
    T6U32 i, broadcast = 1;
    if (!snapshot(&current)) return WOULD_BLOCK;
    if (current.mode == T6_TRANSPORT_MAIN)
        return t6_psp_pdp_send(id, destination, port, data, length, timeout, nonblock);
    if (current.mode != T6_TRANSPORT_PRIVATE) return WOULD_BLOCK;
    if (!t6_queue_packet_current()) return WOULD_BLOCK;
    if (!destination || !data || !length || length > T6_NATIVE_MAX_PAYLOAD) return INVALID_LENGTH;
    for (i = 0; i < 6; ++i) if (destination[i] != 255u) broadcast = 0;
    if (!broadcast && !equal(destination, current.peer, 6)) return WOULD_BLOCK;
    wire[0] = 'T'; wire[1] = '6'; wire[2] = 'G'; wire[3] = 'P';
    wire[4] = 1; wire[5] = T6_NATIVE_ENVELOPE; wire[6] = 0; wire[7] = 0;
    copy(wire + 8, current.token, 16);
    write32(wire + 24, current.epoch); write32(wire + 28, length);
    copy(wire + T6_NATIVE_ENVELOPE, data, length);
    fence(); if (transport_state.generation != current.generation || !t6_queue_packet_current()) return WOULD_BLOCK;
    /* Native broadcast is constrained to the selected opponent in private. */
    return t6_psp_pdp_send(id, current.peer, port, wire,
                         length + T6_NATIVE_ENVELOPE, timeout, nonblock);
}

T6I32 t6_native_recv_o32(T6I32 id, T6U8 sender[6], T6U16 *port, T6U8 *data,
                       T6U32 *length, T6U32 timeout, T6U32 nonblock) {
    TransportState current;
    T6U8 wire[T6_NATIVE_MAX_PAYLOAD + T6_NATIVE_ENVELOPE], actual_sender[6];
    T6U16 actual_port = 0;
    T6U32 size = sizeof(wire), payload;
    T6I32 result;
    if (!snapshot(&current)) return WOULD_BLOCK;
    if (current.mode == T6_TRANSPORT_MAIN)
        return t6_psp_pdp_recv(id, sender, port, data, length, timeout, nonblock);
    if(current.mode==T6_TRANSPORT_DRAIN) {
        T6U32 i;
        /* Do not allocate native RX nodes for old lobby traffic while its
         * already-queued inboxes and cancelled TX nodes retire normally.
         * Always nonblocking and bounded, even under a busy public lobby. */
        for(i=0;i<4u;++i) {
            size=sizeof(wire);
            result=t6_psp_pdp_recv(id,actual_sender,&actual_port,wire,&size,0,1);
            if(result<0)return result;
            fence();if(transport_state.generation!=current.generation)return WOULD_BLOCK;
        }
        return WOULD_BLOCK;
    }
    if (current.mode != T6_TRANSPORT_PRIVATE) return WOULD_BLOCK;
    if (!sender || !port || !data || !length || !*length || *length > T6_NATIVE_MAX_PAYLOAD)
        return INVALID_ARGUMENT;
    result = t6_psp_pdp_recv(id, actual_sender, &actual_port, wire, &size, timeout, nonblock);
    if (result < 0) return result;
    if (size < T6_NATIVE_ENVELOPE || size > sizeof(wire)
        || !equal(actual_sender, current.peer, 6)
        || wire[0] != 'T' || wire[1] != '6' || wire[2] != 'G' || wire[3] != 'P'
        || wire[4] != 1 || wire[5] != T6_NATIVE_ENVELOPE || wire[6] || wire[7]
        || !equal(wire + 8, current.token, 16) || read32(wire + 24) != current.epoch)
        return WOULD_BLOCK;
    payload = read32(wire + 28);
    if (!payload || payload > *length || payload != size - T6_NATIVE_ENVELOPE) return WOULD_BLOCK;
    fence(); if (transport_state.generation != current.generation) return WOULD_BLOCK;
    copy(sender, actual_sender, 6); *port = actual_port;
    copy(data, wire + T6_NATIVE_ENVELOPE, payload); *length = payload;
    return 0;
}

T6I32 t6_native_create_o32(const T6U8 local[6], T6U32 port, T6U32 capacity, T6U32 flags) {
    if (capacity && capacity <= T6_NATIVE_MAX_PAYLOAD) capacity += T6_NATIVE_ENVELOPE;
    return t6_psp_pdp_create(local, port, capacity, flags);
}
