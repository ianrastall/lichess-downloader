/* The page of the database, lists and checksums; what somebody types; positions and moves */
#include "internal.h"
int fuzz_one(const uint8_t *d, size_t n) {
    if (n < 3) return 0;
    char *own = malloc(n - 1);
    memcpy(own, d + 2, n - 2);
    own[n - 2] = 0;
    ld_use_assembly(d[1] & 1);
    char *second = strchr(own, '\1');
    const char *other = second ? second + 1 : "";
    if (second) *second = 0;
    switch (d[0] % 4) {
    case 0: {
        ld_catalog *c = ld_catalog_create();
        ld_catalog_read_page(c, own);
        ld_catalog_read_page(c, other);
        for (size_t s = 0; s < c->count; ++s) for (size_t f = 0; f < c->sets[s].count; ++f) if (!ld_safe_name(c->sets[s].files[f].name) || strlen(c->sets[s].files[f].month) != 7) __builtin_trap();
        ld_catalog_destroy(c);
        break;
    }
    case 1: {
        ld_catalog *c = ld_catalog_create();
        char hex[65];
        ld_catalog_read_lists(c, ld_set_ids[d[1] % 10], own, other);
        if (ld_checksum_in(own, other, hex) && strlen(hex) != 64) __builtin_trap();
        ld_catalog_destroy(c);
        break;
    }
    case 2: {
        ld_request r;
        ld_error e;
        char perfs[256];
        const ld_export w = {.kind = (ld_kind)(d[1] % LD_KINDS), .id = own, .opponent = other, .player = other, .max = d[1], .clocks = true, .lines = d[1] & 16};
        if (ld_plan(&w, &r, &e) == LD_OK) for (const char *p = r.path; *p; ++p) if (*p <= ' ' || *p == '"' || *p == '#' || *p == '\\' || *p == '%') __builtin_trap();
        ld_request_clear(&r);
        ld_perfs_for(&(ld_filter){.without_speeds = d[1] & 63}, other, perfs);
        break;
    }
    default: {
        ld_board b;
        if (!ld_board_read(&b, own, strlen(own))) break;
        char text[100];
        for (const char *m = other; *m;) {
            m += strspn(m, " ");
            const size_t l = strcspn(m, " ");
            ld_move move;
            if (!ld_board_play_san(&b, m, l, &move) && !ld_board_play_uci(&b, m, l, &move)) break;
            m += l;
        }
        ld_board_fen(&b, text);
        ld_board_epd(&b, text);
        ld_move moves[256];
        const size_t count = ld_board_legal(&b, moves);
        if (count > 256) __builtin_trap();
        for (size_t i = 0; i < count; ++i) { char san[12], uci[6]; ld_board_san(&b, moves[i], san); ld_move_uci(moves[i], uci); ld_board next = b; ld_board_play(&next, moves[i]); }
    }
    }
    free(own);
    return 0;
}
