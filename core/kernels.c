#include "internal.h"
#include <immintrin.h>
#include <intrin.h>
#include <string.h>

/* Portable versions. What the assembly does has to equal what these do. */
static size_t find_byte_c(const void *data, size_t size, uint8_t byte) {
    const uint8_t *p = size ? memchr(data, byte, size) : NULL;
    return p ? (size_t)(p - (const uint8_t *)data) : size;
}
static size_t find_pair_c(const void *data, size_t size, uint8_t first, uint8_t second) {
    const uint8_t *p = data;
    for (size_t i = 0; i + 1 < size; ++i) {
        i += find_byte_c(p + i, size - 1 - i, first);
        if (i + 1 < size && p[i + 1] == second) return i;
    }
    return size;
}

/* AVX2 in the processor, and a Windows that saves the wide registers. */
static bool has_avx2(void) {
    int r[4];
    __cpuid(r, 0);
    if (r[0] < 7) return false;
    __cpuid(r, 1);
    if (!(r[2] & (1 << 27)) || !(r[2] & (1 << 28)) || (_xgetbv(0) & 6) != 6) return false;
    __cpuidex(r, 7, 0);
    return (r[1] & (1 << 5)) != 0;
}

/* 0 not looked yet, 1 C, 2 assembly. Any thread may set it; all would find the same. */
static volatile long chosen;
bool ld_use_assembly(bool wanted) {
    const long now = wanted && has_avx2() ? 2 : 1;
    _InterlockedExchange(&chosen, now);
    return now == 2;
}
static bool assembly(void) {
    const long now = chosen;
    return now ? now == 2 : ld_use_assembly(true);
}
size_t ld_find_byte(const void *data, size_t size, uint8_t byte) {
    return assembly() ? ld_find_byte_avx2(data, size, byte) : find_byte_c(data, size, byte);
}
size_t ld_find_pair(const void *data, size_t size, uint8_t first, uint8_t second) {
    return assembly() ? ld_find_pair_avx2(data, size, first, second) : find_pair_c(data, size, first, second);
}
