#pragma once

int rsa2048_sha256_verify(const unsigned char modulus[256],
                          const unsigned char signature[256],
                          const unsigned char digest[32]);
