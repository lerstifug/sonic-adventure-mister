/* A patch makes the MiSTer's game from a disc's files. The game holds the
 * disc's models, motions and stages, which a release can't, so the patch names
 * where they lie in the player's own files and brings the rest: the compiled
 * code, its symbols and the addresses the build set.
 *
 * In the file, all numbers little-endian: the head, a patch_file for each file
 * of the disc, the steps in three columns (lits, copies, moves), and the
 * patch's own bytes. The files with a hash, one after another with their PRS
 * undone, are what the steps copy from. A step takes `lits` of the patch's own
 * bytes, moves on by `moves` from where the last copy ended, and copies. */
#ifndef SA_MISTER_PATCH_H
#define SA_MISTER_PATCH_H

#include <stdint.h>
#include <string.h>

static const char patch_magic[8] = {'S', 'A', 'P', 'A', 'T', 'C', 'H', '1'};

struct patch_head {
    char magic[8];
    char disc[24]; /* the disc's name, for the player */
    uint32_t files, steps, own, size;
    uint8_t sum[32]; /* the game's SHA-256 */
};

struct patch_file {
    char name[56];
    uint32_t size;
    uint32_t whole; /* the size copied from, PRS undone, or 0 for a file only needed to play */
    uint8_t sum[32];
};

struct sha256 {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[64];
};

static inline uint32_t sha256_turn(uint32_t x, int n)
{
    return x >> n | x << (32 - n);
}

static inline void sha256_block(struct sha256 *s, const uint8_t *p)
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64], v[8];
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    }
    for (; i < 64; i++) {
        uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + w[i - 7] + (sha256_turn(a, 7) ^ sha256_turn(a, 18) ^ a >> 3) +
               (sha256_turn(b, 17) ^ sha256_turn(b, 19) ^ b >> 10);
    }
    memcpy(v, s->state, sizeof v);
    for (i = 0; i < 64; i++) {
        uint32_t a = v[0], e = v[4];
        uint32_t one = v[7] + (sha256_turn(e, 6) ^ sha256_turn(e, 11) ^ sha256_turn(e, 25)) +
                       ((e & v[5]) ^ (~e & v[6])) + k[i] + w[i];
        uint32_t two = (sha256_turn(a, 2) ^ sha256_turn(a, 13) ^ sha256_turn(a, 22)) +
                       ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += one;
        v[0] = one + two;
    }
    for (i = 0; i < 8; i++) {
        s->state[i] += v[i];
    }
}

static inline void sha256_start(struct sha256 *s)
{
    static const uint32_t first[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->state, first, sizeof first);
    s->length = 0;
}

static inline void sha256_add(struct sha256 *s, const void *data, size_t n)
{
    const uint8_t *p = data;
    size_t held = s->length % 64;

    s->length += n;
    if (held) {
        size_t take = 64 - held < n ? 64 - held : n;
        memcpy(s->block + held, p, take);
        p += take;
        n -= take;
        if (held + take < 64) {
            return;
        }
        sha256_block(s, s->block);
    }
    for (; n >= 64; p += 64, n -= 64) {
        sha256_block(s, p);
    }
    memcpy(s->block, p, n);
}

static inline void sha256_end(struct sha256 *s, uint8_t sum[32])
{
    uint64_t bits = s->length * 8;
    uint8_t tail[72] = {0x80};
    size_t pad = (119 - s->length % 64) % 64 + 1;
    int i;

    for (i = 0; i < 8; i++) {
        tail[pad + (size_t)i] = (uint8_t)(bits >> (56 - 8 * i));
    }
    sha256_add(s, tail, pad + 8);
    for (i = 0; i < 32; i++) {
        sum[i] = (uint8_t)(s->state[i / 4] >> (24 - 8 * (i % 4)));
    }
}

static inline void sha256(const void *data, size_t n, uint8_t sum[32])
{
    struct sha256 s;

    sha256_start(&s);
    sha256_add(&s, data, n);
    sha256_end(&s, sum);
}

#endif
