#include <stddef.h>

void* memcpy(void* dest, const void* source, size_t size)
{
    unsigned char* out = dest;
    const unsigned char* in = source;
    while (size--) *out++ = *in++;
    return dest;
}

void* memset(void* dest, int byte, size_t size)
{
    unsigned char* out = dest;
    while (size--) *out++ = (unsigned char)byte;
    return dest;
}

int memcmp(const void* left, const void* right, size_t size)
{
    const unsigned char* a = left;
    const unsigned char* b = right;
    while (size--) {
        if (*a != *b) return *a - *b;
        ++a;
        ++b;
    }
    return 0;
}

int strcmp(const char* a, const char* b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return (unsigned char)*a - (unsigned char)*b;
}

size_t strlen(const char* text)
{
    const char* end = text;
    while (*end) ++end;
    return (size_t)(end - text);
}
