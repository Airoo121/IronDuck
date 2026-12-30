#include "queue_guard.h"

/* Birth generation is indexed by native pool slot, never by a guessed pointer
 * hash. Reuse records a fresh birth before the node can be queued again.
 * A room transition advances the generation while every producer is held.
 */
static volatile T6U32 pool_base, generation, packet_generation;
static volatile T6U32 births[T6_NATIVE_TX_SLOTS];
static volatile T6I32 fault;
volatile T6U32 t6_queue_draining;

static void fence(void) {
    __asm__ volatile("sync" ::: "memory");
}
static T6I32 fail(T6I32 code) { fault = code; fence(); return code; }
static T6I32 slot(T6U32 message) {
    T6U32 offset;
    if (!pool_base || message < pool_base + T6_NATIVE_TX_OFFSET) return -1;
    offset = message - pool_base - T6_NATIVE_TX_OFFSET;
    if (offset >= T6_NATIVE_TX_SLOTS * T6_NATIVE_TX_STRIDE
        || offset % T6_NATIVE_TX_STRIDE) return -1;
    return (T6I32)(offset / T6_NATIVE_TX_STRIDE);
}

T6I32 t6_queue_bind(T6U32 pool) {
    T6U32 i;
    if (pool < 0x08800000u || pool > 0x0A000000u - T6_NATIVE_POOL_BYTES || (pool & 3u))
        return fail(-1);
    pool_base = 0; fence();
    for (i = 0; i < T6_NATIVE_TX_SLOTS; ++i) births[i] = 0;
    generation = 1; packet_generation = 0; fault = 0;t6_queue_draining=0;
    fence(); pool_base = pool; fence();
    return 0;
}
T6I32 t6_queue_advance(void) {
    if (!pool_base || fault) return fail(-2);
    if (generation == 0xFFFFFFFFu) return fail(-3);
    ++generation; fence();
    return 0;
}
T6I32 t6_queue_drain(T6U32 enable) {
    if(enable>1u || !pool_base || fault)return fail(-7);
    t6_queue_draining=enable;fence();return 0;
}
T6I32 t6_queue_record(T6U32 message) {
    T6I32 index = slot(message);
    if (index < 0 || fault) return fail(-4);
    births[index] = generation; fence();
    return 0;
}
T6U32 t6_queue_admit(T6U32 message) {
    T6I32 index = slot(message);
    T6U32 first = generation;
    if (index < 0 || fault) { fail(-5); return 0; }
    fence();
    if (t6_queue_draining || births[index] != first || !first) {
        /* State4 is the native cancelled transmit state. Its normal peer
         * update returns the object to this pool and erases its deque entry.
         * Never free a node directly while a worker can own it.
         */
        *(volatile T6U32 *)(message + 8u) = 4;
        fence(); return 0;
    }
    fence(); return first == generation;
}
T6U32 t6_queue_begin_packet(void) {
    if (!pool_base || fault) return 0;
    packet_generation = generation; fence();
    return packet_generation;
}
static T6U32 readable(T6U32 address, T6U32 size) {
    return !(address & 3u) && address >= 0x08800000u && address <= 0x0A000000u-size;
}
T6U32 t6_queue_prepare_packet(T6U32 peer) {
    T6U32 current, last, map_node, end, count = 0;
    if (!t6_queue_begin_packet()) return 0;
    if (!t6_queue_filter_enabled()) return 1;
    if (!readable(peer, 0x48)) { fail(-6); return 0; }
    current = *(volatile T6U32 *)(peer+0x28);
    last = *(volatile T6U32 *)(peer+0x30);
    map_node = *(volatile T6U32 *)(peer+0x34);
    end = *(volatile T6U32 *)(peer+0x38);
    while (current != end) {
        T6U32 message;
        if (count++ >= T6_NATIVE_TX_SLOTS || !readable(current,4)
            || !readable(last,0) || current >= last || last-current > 0x200u) {
            fail(-6); return 0;
        }
        message = *(volatile T6U32 *)current;
        (void)t6_queue_admit(message);
        if (fault) return 0;
        current += 4;
        if (current == last && current != end) {
            if (map_node > 0x0A000000u-8u || !readable(map_node+4,4)) {
                fail(-6); return 0;
            }
            map_node += 4;
            current = *(volatile T6U32 *)map_node;
            if (!readable(current,0x200)) { fail(-6); return 0; }
            last = current+0x200;
        }
    }
    fence(); return t6_queue_packet_current();
}
T6U32 t6_queue_packet_current(void) {
    T6U32 first = generation;
    fence();
    return pool_base && !fault && first && packet_generation == first && generation == first;
}
T6I32 t6_queue_error(void) { return fault; }
T6U32 t6_queue_enabled(void) { return pool_base != 0; }
T6U32 t6_queue_filter_enabled(void) { return pool_base && (generation > 1 || t6_queue_draining); }
