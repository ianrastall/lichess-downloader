/* Games as a server or a file may send them: whole and in pieces, filtered in C and in assembly, always with the same result */
#include "internal.h"
static ld_result take(ld_sieve *s, const char *own, size_t n, uint32_t dice, uint64_t *read, uint64_t *kept) {
    ld_error e;
    ld_result r = LD_OK;
    for (size_t at = 0; at < n && r == LD_OK;) {
        size_t l = dice ? 1 + (dice = dice * 1103515245u + 12345u) % 700 : n;
        if (l > n - at) l = n - at;
        char *piece = malloc(l);
        memcpy(piece, own + at, l);
        r = ld_sieve_feed(s, piece, l, NULL, &e);
        free(piece);
        at += l;
    }
    if (r == LD_OK) r = ld_sieve_finish(s, true, NULL, &e);
    *read = ld_sieve_read(s);
    *kept = ld_sieve_kept(s);
    ld_sieve_destroy(s);
    return r;
}
int fuzz_one(const uint8_t *d, size_t n) {
    if (n < 4) return 0;
    const ld_filter f = {.min_elo = d[0] & 1 ? 1500 : 0, .max_average = d[0] & 2 ? 2500 : 0, .min_moves = d[0] & 4 ? d[1] : 0, .max_moves = d[0] & 8 ? 60 : 0, .without_speeds = d[2] & 63,
        .standard_only = d[0] & 16, .mate_only = d[0] & 32, .no_bots = d[0] & 64, .evaluated_only = d[0] & 128, .played_out_only = d[2] & 64};
    char *own = malloc(n - 3);
    memcpy(own, d + 3, n - 3);
    uint64_t read[3], kept[3];
    ld_use_assembly(false);
    const ld_result a = take(ld_sieve_create(&f, 0), own, n - 3, 0, &read[0], &kept[0]);
    ld_use_assembly(true);
    const ld_result b = take(ld_sieve_create(&f, 0), own, n - 3, 0, &read[1], &kept[1]);
    const ld_result c = take(ld_sieve_create(&f, 0), own, n - 3, d[1] * 77u + 1, &read[2], &kept[2]);
    if (a != b || b != c || read[0] != read[1] || kept[0] != kept[1] || read[1] != read[2] || kept[1] != kept[2]) __builtin_trap();
    ld_game g;
    for (size_t at = 0; ld_next_game(own, n - 3, &at, &g);) { ld_speed(&g); ld_walk_moves(g.moves); }
    free(own);
    return 0;
}
