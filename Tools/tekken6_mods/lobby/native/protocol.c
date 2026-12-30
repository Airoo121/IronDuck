#include "protocol.h"

static void zero_bytes(void *destination, T6U32 length) {
    volatile T6U8 *d = (volatile T6U8 *)destination;
    T6U32 i;
    for (i = 0; i < length; ++i) d[i] = 0;
}
static void copy_bytes(void *destination, const void *source, T6U32 length) {
    volatile T6U8 *d = (volatile T6U8 *)destination;
    const volatile T6U8 *s = (const volatile T6U8 *)source;
    T6U32 i;
    for (i = 0; i < length; ++i) d[i] = s[i];
}
static T6I32 compare_bytes(const T6U8 *a, const T6U8 *b, T6U32 length) {
    T6U32 i;
    for (i = 0; i < length; ++i) {
        if (a[i] < b[i]) return -1;
        if (a[i] > b[i]) return 1;
    }
    return 0;
}
static T6U32 all_zero(const T6U8 *p, T6U32 n) {
    T6U32 i, value = 0;
    for (i = 0; i < n; ++i) value |= p[i];
    return value == 0;
}
static T6U32 valid_mac(const T6U8 *p) {
    T6U32 i, different = 0;
    if (!p || all_zero(p, 6)) return 0;
    for (i = 0; i < 6; ++i) different |= (p[i] ^ 255u);
    return different != 0;
}
static T6U32 valid_group(const T6U8 *p, T6U32 n) {
    T6U32 i, v;
    if (!p || n < 1 || n > 8) return 0;
    for (i = 0; i < n; ++i) {
        v = p[i];
        if (!((v >= 'A' && v <= 'Z') || (v >= 'a' && v <= 'z') ||
              (v >= '0' && v <= '9'))) return 0;
    }
    return 1;
}
static T6U32 read32(const T6U8 *p) {
    return (T6U32)p[0] | ((T6U32)p[1] << 8) |
           ((T6U32)p[2] << 16) | ((T6U32)p[3] << 24);
}
static void write32(T6U8 *p, T6U32 v) {
    p[0] = (T6U8)v; p[1] = (T6U8)(v >> 8);
    p[2] = (T6U8)(v >> 16); p[3] = (T6U8)(v >> 24);
}
static T6U32 packet_crc(const T6U8 *p) {
    T6U32 i, bit, byte, crc = 0xffffffffu;
    for (i = 0; i < T6_PACKET_SIZE; ++i) {
        byte = (i >= 52 && i < 56) ? 0u : p[i];
        crc ^= byte;
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return crc ^ 0xffffffffu;
}
static T6U32 valid_packet(const T6U8 *p, T6U32 length) {
    T6U32 seq, match;
    if (!p || length != T6_PACKET_SIZE) return 0;
    if (p[0] != 'T' || p[1] != '6' || p[2] != 'A' || p[3] != 'R' ||
        p[4] != 1 || p[5] < T6_INVITE || p[5] > T6_LEAVE ||
        p[6] || p[7] || !all_zero(p + 56, 8)) return 0;
    if (!valid_mac(p + 8) || !valid_mac(p + 14) ||
        compare_bytes(p + 8, p + 14, 6) == 0 || all_zero(p + 20, 16) ||
        !valid_group(p + 36, 8)) return 0;
    seq = read32(p + 44); match = read32(p + 48);
    if (!seq || seq == 0xffffffffu || match == 0xffffffffu) return 0;
    return read32(p + 52) == packet_crc(p);
}

/* Exact 64-bit FNV using two 32-bit words. The prime is 0x100000001b3.
 * All products here fit in 32-bit arithmetic, or intentionally wrap modulo
 * 2^32. No compiler-generated 64-bit multiply/divide helper is needed.
 */
static void hash_byte(T6U32 *hi, T6U32 *lo, T6U8 byte) {
    T6U32 low, carry;
    *lo ^= byte;
    low = (*lo & 65535u) * 435u;
    carry = (((*lo >> 16) * 435u) + (low >> 16)) >> 16;
    *hi = (*hi * 435u) + carry + (*lo << 8);
    *lo *= 435u;
}
static void remainder_36pow7(T6U32 hi, T6U32 lo, T6U32 *rh, T6U32 *rl) {
    /* 36^7 = 0x000000123ede4000. Binary long remainder avoids 64-bit divide. */
    T6U32 i, bit, before;
    *rh = *rl = 0;
    for (i = 0; i < 64; ++i) {
        bit = hi >> 31;
        hi = (hi << 1) | (lo >> 31); lo <<= 1;
        *rh = (*rh << 1) | (*rl >> 31); *rl = (*rl << 1) | bit;
        if (*rh > 0x12u || (*rh == 0x12u && *rl >= 0x3ede4000u)) {
            before = *rl;
            *rl -= 0x3ede4000u;
            *rh -= 0x12u + (before < 0x3ede4000u ? 1u : 0u);
        }
    }
}
static T6U32 divide36(T6U32 *hi, T6U32 *lo) {
    T6U32 i, input = *lo, q = 0, remainder = *hi % 36u;
    *hi /= 36u;
    for (i = 0; i < 32; ++i) {
        remainder = (remainder << 1) | (input >> 31); input <<= 1; q <<= 1;
        if (remainder >= 36u) { remainder -= 36u; q |= 1u; }
    }
    *lo = q;
    return remainder;
}
T6_API T6I32 t6_private_group(const T6U8 left[6], const T6U8 right[6],
                            const T6U8 token[16], T6U8 out[8]) {
    static const T6U8 prefix[5] = {'T', '6', 'A', 'R', '1'};
    static const T6U8 alphabet[37] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const T6U8 *first, *second;
    T6U32 i, hi = 0xcbf29ce4u, lo = 0x84222325u, rh, rl;
    if (!valid_mac(left) || !valid_mac(right) || !token || !out ||
        all_zero(token, 16) || compare_bytes(left, right, 6) == 0) return T6_ERR_ARGUMENT;
    first = compare_bytes(left, right, 6) < 0 ? left : right;
    second = first == left ? right : left;
    for (i = 0; i < 5; ++i) hash_byte(&hi, &lo, prefix[i]);
    for (i = 0; i < 6; ++i) hash_byte(&hi, &lo, first[i]);
    for (i = 0; i < 6; ++i) hash_byte(&hi, &lo, second[i]);
    for (i = 0; i < 16; ++i) hash_byte(&hi, &lo, token[i]);
    remainder_36pow7(hi, lo, &rh, &rl);
    out[0] = 'P';
    for (i = 7; i > 0; --i) out[i] = alphabet[divide36(&rh, &rl)];
    return T6_OK;
}

static T6U32 early(const T6Coordinator *c) {
    return c->state >= T6_INVITING && c->state <= T6_COMMITTING;
}
static T6U32 moving(const T6Coordinator *c) {
    return c->state >= T6_DISCONNECTING && c->state <= T6_PROBING;
}
static T6U32 private_state(const T6Coordinator *c) {
    return c->state >= T6_PROBING && c->state <= T6_RESULTS;
}
static T6U32 due(T6U32 now, T6U32 deadline) {
    return (T6I32)(now - deadline) >= 0;
}
static T6I32 time_update(T6Coordinator *c, T6U32 now) {
    if (!c) return T6_ERR_ARGUMENT;
    if (c->error < 0) return c->error;
    if (c->has_now && (now - c->now) >= 0x80000000u) {
        c->error = T6_ERR_CLOCK;
        return c->error;
    }
    c->now = now; c->has_now = 1;
    return T6_OK;
}
static T6U32 known_peer(const T6Coordinator *c, const T6U8 *peer) {
    T6U32 i;
    for (i = 0; i < c->known_count; ++i)
        if (compare_bytes(c->known[i], peer, 6) == 0) return 1;
    return 0;
}
static T6U32 retired_session(const T6Coordinator *c, const T6U8 *peer, const T6U8 *token) {
    T6U32 i;
    for (i = 0; i < c->retired_count; ++i)
        if (compare_bytes(c->retired[i].peer, peer, 6) == 0 &&
            compare_bytes(c->retired[i].token, token, 16) == 0) return 1;
    return 0;
}
static T6Action *emit(T6Coordinator *c, T6U32 kind, T6U32 reason) {
    T6Action *a;
    T6U32 index;
    if (c->error < 0) return 0;
    if (c->action_count >= T6_ACTIONS) { c->error = T6_ERR_QUEUE; return 0; }
    index = (c->action_head + c->action_count) & (T6_ACTIONS - 1u);
    a = &c->actions[index]; zero_bytes(a, (T6U32)sizeof(*a));
    a->kind = kind; a->reason = reason;
    a->operation = c->operation; a->match_id = c->match_id;
    copy_bytes(a->peer, c->peer, 6);
    ++c->action_count;
    return a;
}
static void begin_return(T6Coordinator *c, T6U32 reason, T6U32 notify);
static T6U32 send_kind(T6Coordinator *c, T6U32 kind, T6U32 round) {
    T6Action *a;
    if (!valid_mac(c->peer) || c->error < 0) return 0;
    /* Retrying an identical UNSENT tail message adds no information. While
     * the adapter drains native packets, periodic/proposal-triggered ACKs
     * otherwise exhaust all32 actions before the bounded handover deadline.
     * Keep its original sequence/CRC and FIFO position. Never merge across
     * another kind, session, match or native operation barrier. A message
     * already popped by the adapter still has one queued retry behind it. */
    if(c->action_count && c->action_count<=T6_ACTIONS) {
        a=&c->actions[(c->action_head+c->action_count-1u)&(T6_ACTIONS-1u)];
        if(a->kind==T6_ACT_SEND && a->operation==c->operation && a->match_id==c->match_id
           && a->packet[5]==kind && read32(a->packet+48)==round
           && !compare_bytes(a->peer,c->peer,6) && !compare_bytes(a->packet+20,c->token,16))return 1;
    }
    ++c->sequence;
    if (c->sequence == 0xffffffffu || c->sequence == 0) {
        begin_return(c, T6_REASON_SEQUENCE_EXHAUSTED, 0);
        return 0;
    }
    a = emit(c, T6_ACT_SEND, T6_REASON_NONE);
    if (!a) return 0;
    a->packet[0] = 'T'; a->packet[1] = '6'; a->packet[2] = 'A'; a->packet[3] = 'R';
    a->packet[4] = 1; a->packet[5] = (T6U8)kind;
    copy_bytes(a->packet + 8, c->local, 6); copy_bytes(a->packet + 14, c->peer, 6);
    copy_bytes(a->packet + 20, c->token, 16); copy_bytes(a->packet + 36, c->room, 8);
    write32(a->packet + 44, c->sequence); write32(a->packet + 48, round);
    write32(a->packet + 52, packet_crc(a->packet));
    return 1;
}
static T6I32 set_session(T6Coordinator *c, const T6U8 *peer, const T6U8 *token) {
    T6U8 room[8];
    T6I32 result = t6_private_group(c->local, peer, token, room);
    if (result < 0) return result;
    if (c->main_length == 8 && compare_bytes(room, c->main_group, 8) == 0) return T6_ERR_COLLISION;
    copy_bytes(c->peer, peer, 6); copy_bytes(c->token, token, 16); copy_bytes(c->room, room, 8);
    c->sequence = c->match_id = c->highest_received = 0;
    zero_bytes(c->received, (T6U32)sizeof(c->received));
    c->saw_hello = c->saw_ready = c->saw_ready_ack = 0;
    c->local_rematch = c->remote_rematch = 0;
    return T6_OK;
}
static void return_main(T6Coordinator *c, T6U32 reason) {
    T6Retired *r;
    if (valid_mac(c->peer)) {
        r = &c->retired[c->retired_next];
        copy_bytes(r->peer, c->peer, 6); copy_bytes(r->token, c->token, 16);
        c->retired_next = (c->retired_next + 1u) & (T6_RETIRED_SESSIONS - 1u);
        if (c->retired_count < T6_RETIRED_SESSIONS) ++c->retired_count;
    }
    zero_bytes(c->peer, 6); zero_bytes(c->token, 16); zero_bytes(c->room, 8);
    zero_bytes(c->received, (T6U32)sizeof(c->received));
    c->state = T6_MAIN;
    copy_bytes(c->actual_group, c->main_group, 8); c->actual_length = c->main_length;
    emit(c, T6_ACT_MAIN_READY, reason);
}
static void negotiate(T6Coordinator *c) {
    emit(c, T6_ACT_HOLD_MATCH, T6_REASON_NONE);
    c->deadline = c->now + T6_MOVE_TIMEOUT_US; c->retry_at = c->now + T6_RETRY_US;
    c->state = compare_bytes(c->local, c->peer, 6) < 0 ? T6_PROPOSAL : T6_WAIT_PROPOSE;
    if (c->state == T6_PROPOSAL) send_kind(c, T6_PROPOSE, c->match_id);
}
static void begin_move(T6Coordinator *c) {
    c->state = T6_DISCONNECTING; c->deadline = c->now + T6_MOVE_TIMEOUT_US;
    ++c->operation; emit(c, T6_ACT_DISCONNECT, T6_REASON_HANDOFF);
}
static void begin_return(T6Coordinator *c, T6U32 reason, T6U32 notify) {
    if (c->state == T6_RETURN_DISCONNECT || c->state == T6_RETURN_JOIN ||
        c->state == T6_OFFLINE || c->state == T6_MAIN || c->error < 0) return;
    emit(c, T6_ACT_HOLD_MATCH, reason);
    /* Set state before sending to make a sequence-exhaustion callback finite. */
    c->state = T6_RETURN_DISCONNECT;
    if (notify) send_kind(c, T6_LEAVE, c->match_id);
    c->deadline = c->now + T6_MOVE_TIMEOUT_US;
    ++c->operation; emit(c, T6_ACT_DISCONNECT, reason);
}
static void timeout(T6Coordinator *c) {
    if (early(c)) {
        send_kind(c, T6_CANCEL, c->match_id);
        if (c->error == 0) return_main(c, T6_REASON_PRIVATE_TIMEOUT);
    } else if (moving(c) || private_state(c)) begin_return(c, T6_REASON_PRIVATE_TIMEOUT, 1);
    else if (c->state == T6_RETURN_DISCONNECT || c->state == T6_RETURN_JOIN) {
        c->state = T6_OFFLINE; emit(c, T6_ACT_OFFLINE, T6_REASON_RETURN_TIMEOUT);
    }
}
static void try_rematch(T6Coordinator *c) {
    if (c->state == T6_RESULTS && c->local_rematch && c->remote_rematch) {
        if (c->match_id >= 0xfffffffeu) { begin_return(c, T6_REASON_MATCH_EXHAUSTED, 1); return; }
        ++c->match_id; c->local_rematch = c->remote_rematch = 0; c->state = T6_ACTIVE;
        if (send_kind(c, T6_REMATCH_ACK, c->match_id)) emit(c, T6_ACT_REMATCH, T6_REASON_NONE);
    }
}

T6_API T6U32 t6_context_size(void) { return (T6U32)sizeof(T6Coordinator); }
T6_API T6U32 t6_action_size(void) { return (T6U32)sizeof(T6Action); }
T6_API T6U32 t6_state(const T6Coordinator *c) { return c ? c->state : T6_OFFLINE; }
T6_API T6U32 t6_operation(const T6Coordinator *c) { return c ? c->operation : 0; }
T6_API T6U32 t6_match_id(const T6Coordinator *c) { return c ? c->match_id : 0; }
T6_API T6I32 t6_pop_action(T6Coordinator *c, T6Action *out) {
    if (!c || !out) return T6_ERR_ARGUMENT;
    if (!c->action_count) return 0;
    copy_bytes(out, &c->actions[c->action_head], (T6U32)sizeof(*out));
    c->action_head = (c->action_head + 1u) & (T6_ACTIONS - 1u); --c->action_count;
    return 1;
}
T6_API T6U32 t6_get_room(const T6Coordinator *c, T6U8 out[8]) {
    if (!c || !out) return 0;
    copy_bytes(out, c->room, 8); return all_zero(c->room, 8) ? 0u : 8u;
}
T6_API T6U32 t6_get_actual_group(const T6Coordinator *c, T6U8 out[8]) {
    if (!c || !out) return 0;
    copy_bytes(out, c->actual_group, 8); return c->actual_length;
}
T6_API T6I32 t6_set_known(T6Coordinator *c, const T6U8 *peers, T6U32 count) {
    T6U8 saved[T6_MAX_KNOWN * 6u];
    T6U32 i, j, duplicate;
    if (!c || count > T6_MAX_KNOWN || (!peers && count)) return T6_ERR_ARGUMENT;
    for (i = 0; i < count; ++i)
        if (!valid_mac(peers + i * 6u) || compare_bytes(peers + i * 6u, c->local, 6) == 0)
            return T6_ERR_ARGUMENT;
    if (count) copy_bytes(saved, peers, count * 6u);
    c->known_count = 0; zero_bytes(c->known, (T6U32)sizeof(c->known));
    for (i = 0; i < count; ++i) {
        duplicate = 0;
        for (j = 0; j < c->known_count; ++j)
            if (compare_bytes(c->known[j], saved + i * 6u, 6) == 0) duplicate = 1;
        if (!duplicate) copy_bytes(c->known[c->known_count++], saved + i * 6u, 6);
    }
    return T6_OK;
}
T6_API T6I32 t6_init(T6Coordinator *c, const T6U8 local[6], const T6U8 main[8],
                   T6U32 main_length, const T6U8 *peers, T6U32 count) {
    T6U8 saved_local[6], saved_main[8], saved_peers[T6_MAX_KNOWN * 6u];
    T6U32 i;
    if (!c || !valid_mac(local) || !valid_group(main, main_length) ||
        count > T6_MAX_KNOWN || (!peers && count)) return T6_ERR_ARGUMENT;
    for (i = 0; i < count; ++i)
        if (!valid_mac(peers + i * 6u) || compare_bytes(peers + i * 6u, local, 6) == 0)
            return T6_ERR_ARGUMENT;
    copy_bytes(saved_local, local, 6); copy_bytes(saved_main, main, main_length);
    if (count) copy_bytes(saved_peers, peers, count * 6u);
    zero_bytes(c, (T6U32)sizeof(*c));
    copy_bytes(c->local, saved_local, 6); copy_bytes(c->main_group, saved_main, main_length);
    copy_bytes(c->actual_group, saved_main, main_length);
    c->main_length = c->actual_length = main_length; c->state = T6_MAIN;
    return t6_set_known(c, saved_peers, count);
}
T6_API T6I32 t6_invite(T6Coordinator *c, const T6U8 peer[6], const T6U8 token[16], T6U32 now) {
    T6I32 result = time_update(c, now);
    if (result < 0) return result;
    if (!valid_mac(peer) || !token || !known_peer(c, peer) || retired_session(c, peer, token)) return T6_ERR_ARGUMENT;
    if (c->state != T6_MAIN) return T6_ERR_STATE;
    result = set_session(c, peer, token); if (result < 0) return result;
    c->state = T6_INVITING; c->deadline = now + T6_INVITE_TIMEOUT_US; c->retry_at = now + T6_RETRY_US;
    send_kind(c, T6_INVITE, c->match_id); return c->error;
}
T6_API T6I32 t6_accept(T6Coordinator *c, T6U32 now) {
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (c->state != T6_INVITED) return T6_ERR_STATE;
    send_kind(c, T6_ACCEPT, c->match_id); negotiate(c); return c->error;
}
T6_API T6I32 t6_decline(T6Coordinator *c, T6U32 now) {
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (c->state != T6_INVITED) return T6_ERR_STATE;
    send_kind(c, T6_DECLINE, c->match_id); return_main(c, T6_REASON_DECLINED); return c->error;
}
T6_API T6I32 t6_cancel(T6Coordinator *c, T6U32 now) {
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (early(c)) { send_kind(c, T6_CANCEL, c->match_id); return_main(c, T6_REASON_CANCELLED); }
    else if (moving(c) || private_state(c)) begin_return(c, T6_REASON_CANCELLED, 1);
    return c->error;
}
T6_API T6I32 t6_leave(T6Coordinator *c, T6U32 now) {
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (moving(c) || private_state(c)) begin_return(c, T6_REASON_PLAYER_LEFT, 1);
    else return t6_cancel(c, now);
    return c->error;
}
T6_API T6I32 t6_receive(T6Coordinator *c, const T6U8 *p, T6U32 length,
                      const T6U8 sender[6], T6U32 now) {
    T6U8 room[8]; T6U32 seq, match, kind, i, index, leader; T6Received *entry;
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (!valid_packet(p, length) || !valid_mac(sender)) return T6_IGNORED;
    if (compare_bytes(sender, p + 8, 6) || compare_bytes(c->local, p + 14, 6) || !known_peer(c, sender)) return T6_IGNORED;
    if (t6_private_group(c->local, sender, p + 20, room) < 0 || compare_bytes(room, p + 36, 8) ||
        (c->main_length == 8 && compare_bytes(room, c->main_group, 8) == 0) ||
        retired_session(c, sender, p + 20)) return T6_IGNORED;
    kind = p[5]; leader = compare_bytes(c->local, sender, 6) < 0;
    if (kind == T6_INVITE && c->state == T6_MAIN) {
        result = set_session(c, sender, p + 20); if (result < 0) return result;
        c->state = T6_INVITED; c->deadline = now + T6_INVITE_TIMEOUT_US; c->retry_at = now + T6_RETRY_US;
        emit(c, T6_ACT_INVITATION, T6_REASON_NONE);
    } else if (kind == T6_INVITE && c->state == T6_INVITING &&
               compare_bytes(sender, c->peer, 6) == 0 && compare_bytes(p + 20, c->token, 16) != 0) {
        if (leader) return T6_IGNORED;
        result = set_session(c, sender, p + 20); if (result < 0) return result;
        send_kind(c, T6_ACCEPT, c->match_id); negotiate(c);
    }
    if (compare_bytes(sender, c->peer, 6) || compare_bytes(p + 20, c->token, 16) ||
        compare_bytes(p + 36, c->room, 8)) return T6_IGNORED;
    if ((early(c) || moving(c)) && due(now, c->deadline)) { timeout(c); return c->error < 0 ? c->error : T6_IGNORED; }
    seq = read32(p + 44); match = read32(p + 48);
    if (seq <= c->highest_received && c->highest_received - seq >= T6_RECEIVE_WINDOW) return T6_IGNORED;
    index = seq & (T6_RECEIVE_WINDOW - 1u); entry = &c->received[index];
    if (entry->used && entry->sequence == seq && compare_bytes(entry->packet, p, T6_PACKET_SIZE)) return T6_IGNORED;
    if (seq > c->highest_received) c->highest_received = seq;
    for (i = 0; i < T6_RECEIVE_WINDOW; ++i)
        if (c->received[i].used && c->received[i].sequence <= c->highest_received &&
            c->highest_received - c->received[i].sequence >= T6_RECEIVE_WINDOW) c->received[i].used = 0;
    entry->sequence = seq; entry->used = 1; copy_bytes(entry->packet, p, T6_PACKET_SIZE);
    if (kind == T6_CANCEL || kind == T6_DECLINE || kind == T6_LEAVE) {
        if (early(c)) return_main(c, T6_REASON_PEER_LEFT);
        else if (moving(c) || private_state(c)) begin_return(c, T6_REASON_PEER_LEFT, 0);
        return c->error;
    }
    if (kind == T6_INVITE) {
        if (c->state == T6_WAIT_PROPOSE) send_kind(c, T6_ACCEPT, c->match_id);
        else if (c->state == T6_PROPOSAL || c->state == T6_COMMITTING)
            send_kind(c, c->state == T6_PROPOSAL ? T6_PROPOSE : T6_COMMIT, c->match_id);
    } else if (kind == T6_ACCEPT && c->state == T6_INVITING) negotiate(c);
    else if (kind == T6_PROPOSE && !leader &&
             (c->state == T6_INVITING || c->state == T6_WAIT_PROPOSE || c->state == T6_WAIT_COMMIT)) {
        if (c->state == T6_INVITING) negotiate(c);
        c->state = T6_WAIT_COMMIT; send_kind(c, T6_ACK, c->match_id);
    } else if (kind == T6_ACK && leader && (c->state == T6_PROPOSAL || c->state == T6_COMMITTING)) {
        c->state = T6_COMMITTING; send_kind(c, T6_COMMIT, c->match_id);
    } else if (kind == T6_COMMIT && !leader && c->state == T6_WAIT_COMMIT) {
        if (send_kind(c, T6_COMMIT_ACK, c->match_id)) begin_move(c);
    } else if (kind == T6_COMMIT_ACK && leader && c->state == T6_COMMITTING) begin_move(c);
    else if ((kind == T6_HELLO || kind == T6_READY || kind == T6_READY_ACK || kind == T6_HEARTBEAT) && private_state(c)) {
        c->last_peer = now;
        if (kind == T6_HELLO) { c->saw_hello = 1; send_kind(c, T6_READY, c->match_id); }
        else if (kind == T6_READY) { c->saw_ready = 1; send_kind(c, T6_READY_ACK, c->match_id); }
        else if (kind == T6_READY_ACK) c->saw_ready_ack = 1;
        if (c->state == T6_PROBING && c->saw_hello && c->saw_ready && c->saw_ready_ack) {
            c->state = T6_ACTIVE; emit(c, T6_ACT_START_MATCH, T6_REASON_NONE);
        }
    } else if (kind == T6_REMATCH && (c->state == T6_ACTIVE || c->state == T6_RESULTS)) {
        if (c->match_id < 0xfffffffeu && match == c->match_id + 1u) {
            c->remote_rematch = 1; c->last_peer = now; try_rematch(c);
        } else if (match == c->match_id && c->state == T6_ACTIVE && c->match_id > 0)
            send_kind(c, T6_REMATCH_ACK, c->match_id);
    } else if (kind == T6_REMATCH_ACK && c->state == T6_RESULTS && c->local_rematch &&
               c->match_id < 0xfffffffeu && match == c->match_id + 1u) {
        c->remote_rematch = 1; c->last_peer = now; try_rematch(c);
    }
    return c->error;
}
T6_API T6I32 t6_tick(T6Coordinator *c, T6U32 now) {
    T6U32 kind = 0;
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if ((early(c) || moving(c) || c->state == T6_RETURN_DISCONNECT || c->state == T6_RETURN_JOIN) &&
        due(now, c->deadline)) { timeout(c); return c->error; }
    if ((c->state == T6_ACTIVE || c->state == T6_RESULTS) && now - c->last_peer >= T6_PEER_TIMEOUT_US) {
        begin_return(c, T6_REASON_PEER_TIMEOUT, 1); return c->error;
    }
    if (!due(now, c->retry_at)) return T6_OK;
    c->retry_at = now + ((c->state == T6_ACTIVE || c->state == T6_RESULTS) ? T6_HEARTBEAT_US : T6_RETRY_US);
    if (c->state == T6_INVITING) kind = T6_INVITE;
    else if (c->state == T6_WAIT_PROPOSE) kind = T6_ACCEPT;
    else if (c->state == T6_PROPOSAL) kind = T6_PROPOSE;
    else if (c->state == T6_WAIT_COMMIT) kind = T6_ACK;
    else if (c->state == T6_COMMITTING) kind = T6_COMMIT;
    else if (c->state == T6_PROBING) kind = T6_HELLO;
    else if (c->state == T6_ACTIVE || c->state == T6_RESULTS) kind = T6_HEARTBEAT;
    if (kind) send_kind(c, kind, c->match_id);
    if (c->state == T6_RESULTS && c->local_rematch && c->match_id < 0xfffffffeu)
        send_kind(c, T6_REMATCH, c->match_id + 1u);
    return c->error;
}
T6_API T6I32 t6_disconnected(T6Coordinator *c, T6U32 operation, T6U32 now) {
    T6Action *a;
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (operation != c->operation) return T6_IGNORED;
    zero_bytes(c->actual_group, 8); c->actual_length = 0;
    if (c->state == T6_DISCONNECTING || c->state == T6_RETURN_DISCONNECT) {
        c->state = c->state == T6_DISCONNECTING ? T6_JOINING : T6_RETURN_JOIN;
        ++c->operation; a = emit(c, T6_ACT_JOIN, T6_REASON_NONE);
        if (a) copy_bytes(a->group, c->state == T6_JOINING ? c->room : c->main_group, 8);
    } else if (private_state(c) || c->state == T6_JOINING) begin_return(c, T6_REASON_UNEXPECTED_DISCONNECT, 1);
    else if (c->state == T6_MAIN) {
        c->state = T6_OFFLINE; emit(c, T6_ACT_HOLD_MATCH, T6_REASON_MAIN_DISCONNECTED);
        emit(c, T6_ACT_OFFLINE, T6_REASON_MAIN_DISCONNECTED);
    }
    return c->error;
}
T6_API T6I32 t6_connected(T6Coordinator *c, const T6U8 name[8], T6U32 length,
                        T6U32 operation, T6U32 now) {
    const T6U8 *expected; T6U32 expected_length;
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (!valid_group(name, length)) return T6_ERR_ARGUMENT;
    if (operation != c->operation || (c->state != T6_JOINING && c->state != T6_RETURN_JOIN)) return T6_IGNORED;
    expected = c->state == T6_JOINING ? c->room : c->main_group;
    expected_length = c->state == T6_JOINING ? 8u : c->main_length;
    zero_bytes(c->actual_group, 8); copy_bytes(c->actual_group, name, length); c->actual_length = length;
    if (length != expected_length || compare_bytes(name, expected, length)) {
        begin_return(c, T6_REASON_WRONG_GROUP, 0); return c->error < 0 ? c->error : T6_IGNORED;
    }
    if (c->state == T6_RETURN_JOIN) return_main(c, T6_REASON_RETURNED);
    else if (due(now, c->deadline)) begin_return(c, T6_REASON_PRIVATE_TIMEOUT, 1);
    else {
        c->state = T6_PROBING; c->last_peer = now; c->retry_at = now + T6_RETRY_US;
        send_kind(c, T6_HELLO, c->match_id);
    }
    return c->error;
}
T6_API T6I32 t6_members(T6Coordinator *c, const T6U8 *members, T6U32 count, T6U32 now) {
    T6U32 i; T6Action *a;
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (count > T6_MAX_KNOWN || (!members && count)) return T6_ERR_ARGUMENT;
    if (!private_state(c)) return T6_IGNORED;
    for (i = 0; i < count; ++i) {
        if (!valid_mac(members + i * 6u)) return T6_ERR_ARGUMENT;
        if (compare_bytes(members + i * 6u, c->local, 6) && compare_bytes(members + i * 6u, c->peer, 6)) {
            a = emit(c, T6_ACT_REJECT_PEER, T6_REASON_UNEXPECTED_PEER);
            if (a) copy_bytes(a->peer, members + i * 6u, 6);
            begin_return(c, T6_REASON_UNEXPECTED_PEER, 1);
            break;
        }
    }
    return c->error;
}
T6_API T6I32 t6_match_finished(T6Coordinator *c, T6U32 now) {
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (c->state != T6_ACTIVE) return T6_ERR_STATE;
    c->state = T6_RESULTS; return T6_OK;
}
T6_API T6I32 t6_request_rematch(T6Coordinator *c, T6U32 now) {
    T6I32 result = time_update(c, now); if (result < 0) return result;
    if (c->state != T6_RESULTS) return T6_ERR_STATE;
    if (c->match_id >= 0xfffffffeu) { begin_return(c, T6_REASON_MATCH_EXHAUSTED, 1); return c->error; }
    c->local_rematch = 1; send_kind(c, T6_REMATCH, c->match_id + 1u);
    try_rematch(c); return c->error;
}
