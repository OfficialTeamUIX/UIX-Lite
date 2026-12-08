#include "rsa_verify.h"

/* RSA-2048 public verification with fixed exponent 65537, PKCS#1 v1.5. */
enum { WORDS = 64, BYTES = 256 };
typedef unsigned int Word;
typedef unsigned long long Wide;

static void decode(Word out[WORDS], const unsigned char bytes[BYTES])
{
    for (unsigned i = 0; i < WORDS; ++i) {
        const unsigned char* p = bytes + BYTES - 4*(i+1);
        out[i] = (Word)p[0]<<24 | (Word)p[1]<<16 | (Word)p[2]<<8 | p[3];
    }
}

static int compare(const Word* a, const Word* b)
{
    for (unsigned i = WORDS; i; --i) {
        if (a[i-1] != b[i-1]) return a[i-1] > b[i-1] ? 1 : -1;
    }
    return 0;
}

static void add_mod(Word* out, const Word* term, const Word* modulus)
{
    Wide carry = 0;
    for (unsigned i = 0; i < WORDS; ++i) {
        carry += (Wide)out[i] + term[i];
        out[i] = (Word)carry;
        carry >>= 32;
    }
    if (carry || compare(out, modulus) >= 0) {
        Wide borrow = 0;
        for (unsigned i = 0; i < WORDS; ++i) {
            Wide sub = (Wide)modulus[i] + borrow;
            borrow = out[i] < sub;
            out[i] -= (Word)sub;
        }
    }
}

static void multiply(Word* out, const Word* a, const Word* b, const Word* modulus)
{
    Word product[WORDS] = {0};
    for (unsigned i = WORDS; i; --i) {
        Word bits = b[i-1];
        for (unsigned j = 0; j < 32; ++j) {
            add_mod(product, product, modulus);
            if (bits & 0x80000000u) add_mod(product, a, modulus);
            bits <<= 1;
        }
    }
    for (unsigned i = 0; i < WORDS; ++i) out[i] = product[i];
}

int rsa2048_sha256_verify(const unsigned char modulus[BYTES],
                          const unsigned char signature[BYTES],
                          const unsigned char digest[32])
{
    static const unsigned char sha256_info[] = {
        0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,
        0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20
    };
    Word mod[WORDS], sig[WORDS], power[WORDS];
    if (!(modulus[0] & 0x80) || !(modulus[255] & 1)) return 0;
    decode(mod, modulus);
    decode(sig, signature);
    if (compare(sig, mod) >= 0) return 0;
    for (unsigned i = 0; i < WORDS; ++i) power[i] = sig[i];
    for (unsigned i = 0; i < 16; ++i) multiply(power, power, power, mod);
    multiply(power, power, sig, mod);

    const unsigned separator = BYTES - sizeof(sha256_info) - 32 - 1;
    for (unsigned i = 0; i < BYTES; ++i) {
        unsigned expected = i == 0 ? 0 : i == 1 ? 1 : i < separator ? 255 :
                            i == separator ? 0 : i < separator + 1 + sizeof(sha256_info) ?
                            sha256_info[i-separator-1] :
                            digest[i-separator-1-sizeof(sha256_info)];
        unsigned actual = (power[(BYTES-1-i)/4] >> ((3-i%4)*8)) & 255;
        if (actual != expected) return 0;
    }
    return 1;
}
