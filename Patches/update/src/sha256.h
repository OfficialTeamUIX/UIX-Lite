#pragma once

typedef struct {
    unsigned int state[8];
    unsigned long long bytes;
    unsigned int used;
    unsigned char block[64];
} Sha256;

void sha256_init(Sha256* ctx);
void sha256_update(Sha256* ctx, const unsigned char* data, unsigned int length);
void sha256_final(Sha256* ctx, unsigned char digest[32]);
