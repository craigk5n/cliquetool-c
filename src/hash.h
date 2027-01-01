/* Hash functions for the tables in table.h.
 *
 * Rust's standard tables use SipHash-1-3, so that is the default here to keep
 * performance comparisons about the language. Building with FAST_HASH uses a
 * much cheaper hash for node ids instead. */
#ifndef HASH_H
#define HASH_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Any constants will do, as nothing depends on the order of the tables. */
#define HASH_KEY_0 UINT64_C(0x0706050403020100)
#define HASH_KEY_1 UINT64_C(0x0f0e0d0c0b0a0908)

typedef struct {
    uint64_t v0, v1, v2, v3;
} SipState;

static inline uint64_t rotate_left(uint64_t value, int bits) {
    return value << bits | value >> (64 - bits);
}

static inline void sip_round(SipState *s) {
    s->v0 += s->v1;
    s->v1 = rotate_left(s->v1, 13) ^ s->v0;
    s->v0 = rotate_left(s->v0, 32);
    s->v2 += s->v3;
    s->v3 = rotate_left(s->v3, 16) ^ s->v2;
    s->v0 += s->v3;
    s->v3 = rotate_left(s->v3, 21) ^ s->v0;
    s->v2 += s->v1;
    s->v1 = rotate_left(s->v1, 17) ^ s->v2;
    s->v2 = rotate_left(s->v2, 32);
}

static inline SipState sip_start(void) {
    return (SipState){
        HASH_KEY_0 ^ UINT64_C(0x736f6d6570736575),
        HASH_KEY_1 ^ UINT64_C(0x646f72616e646f6d),
        HASH_KEY_0 ^ UINT64_C(0x6c7967656e657261),
        HASH_KEY_1 ^ UINT64_C(0x7465646279746573),
    };
}

static inline void sip_add(SipState *s, uint64_t word) {
    s->v3 ^= word;
    sip_round(s);
    s->v0 ^= word;
}

static inline uint64_t sip_finish(SipState *s) {
    s->v2 ^= 0xff;
    sip_round(s);
    sip_round(s);
    sip_round(s);
    return s->v0 ^ s->v1 ^ s->v2 ^ s->v3;
}

static inline uint64_t hash_id(size_t id) {
#ifdef FAST_HASH
    return (uint64_t)id * UINT64_C(0x9e3779b97f4a7c15);
#else
    SipState state = sip_start();
    sip_add(&state, id);
    sip_add(&state, (uint64_t)sizeof(uint64_t) << 56);
    return sip_finish(&state);
#endif
}

static inline uint64_t hash_bytes(const char *data, size_t len) {
    SipState state = sip_start();
    size_t i = 0;
    for (; i + 8 <= len; i += 8) {
        uint64_t word;
        memcpy(&word, data + i, 8);
        sip_add(&state, word);
    }
    uint64_t last = (uint64_t)len << 56;
    for (int shift = 0; i < len; i++, shift += 8) {
        last |= (uint64_t)(unsigned char)data[i] << shift;
    }
    sip_add(&state, last);
    return sip_finish(&state);
}

#endif
