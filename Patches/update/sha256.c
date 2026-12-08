#include "sha256.h"

static const unsigned int constants[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static unsigned int rotate(unsigned int value, unsigned int bits)
{
    return (value >> bits) | (value << (32 - bits));
}

static void transform(Sha256* ctx)
{
    unsigned int words[64];
    for (unsigned int i = 0; i < 16; ++i) {
        const unsigned char* p = ctx->block + i * 4;
        words[i] = ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
                   ((unsigned int)p[2] << 8) | p[3];
    }
    for (unsigned int i = 16; i < 64; ++i) {
        unsigned int x = words[i-15], y = words[i-2];
        words[i] = words[i-16] + (rotate(x,7) ^ rotate(x,18) ^ (x >> 3)) +
                   words[i-7] + (rotate(y,17) ^ rotate(y,19) ^ (y >> 10));
    }
    unsigned int a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    unsigned int e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (unsigned int i = 0; i < 64; ++i) {
        unsigned int choice = (e & f) ^ (~e & g);
        unsigned int majority = (a & b) ^ (a & c) ^ (b & c);
        unsigned int first = h + (rotate(e,6) ^ rotate(e,11) ^ rotate(e,25)) +
                             choice + constants[i] + words[i];
        unsigned int second = (rotate(a,2) ^ rotate(a,13) ^ rotate(a,22)) + majority;
        h = g; g = f; f = e; e = d + first;
        d = c; c = b; b = a; a = first + second;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void sha256_init(Sha256* ctx)
{
    static const unsigned int initial[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    for (unsigned int i = 0; i < 8; ++i) ctx->state[i] = initial[i];
    ctx->bytes = 0;
    ctx->used = 0;
}

void sha256_update(Sha256* ctx, const unsigned char* data, unsigned int length)
{
    ctx->bytes += length;
    while (length--) {
        ctx->block[ctx->used++] = *data++;
        if (ctx->used == sizeof(ctx->block)) {
            transform(ctx);
            ctx->used = 0;
        }
    }
}

void sha256_final(Sha256* ctx, unsigned char digest[32])
{
    unsigned long long bits = ctx->bytes << 3;
    const unsigned char start = 0x80, zero = 0;
    unsigned char length[8];
    for (unsigned int i = 0; i < 8; ++i) length[7-i] = (unsigned char)(bits >> (8*i));
    sha256_update(ctx, &start, 1);
    while (ctx->used != 56) sha256_update(ctx, &zero, 1);
    sha256_update(ctx, length, 8);
    for (unsigned int i = 0; i < 32; ++i)
        digest[i] = (unsigned char)(ctx->state[i/4] >> (24 - 8*(i%4)));
}
