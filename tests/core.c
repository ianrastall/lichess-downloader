#include "internal.h"
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static char *load(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    rewind(f);
    char *text = malloc((size_t)n + 1);
    if (text) { *size = fread(text, 1, (size_t)n, f); text[*size] = 0; }
    fclose(f);
    return text;
}
static void copy(const char *from, const char *to) {
    size_t size = 0;
    char *text = load(from, &size);
    FILE *f = fopen(to, "wb");
    if (text && f) fwrite(text, 1, size, f);
    if (f) fclose(f);
    free(text);
}
static unsigned seed = 7;
static unsigned roll(void) { seed = seed * 1103515245u + 12345u; return seed >> 16 & 0x7fff; }

/* Assembly and C have to agree, and with the plainest loop, wherever the data lies and ends. */
static void kernels(bool assembly) {
    if (ld_use_assembly(assembly) != assembly) { printf("This processor has no AVX2; C is used.\n"); }
    char *page = malloc(4096);
    if (!page) { ++bad; return; }
    for (int round = 0; round < 60000; ++round) {
        const size_t from = roll() % 64, size = round % 3 ? roll() % 140 : roll() % 3000;
        const unsigned kinds = 2 + roll() % 30;
        for (size_t i = 0; i < size; ++i) page[from + i] = (char)('a' + roll() % kinds);
        /* A match just outside must not be found. */
        page[from + size] = 'a';
        page[from + size + 1] = 'b';
        size_t byte = 0, pair = 0;
        while (byte < size && page[from + byte] != 'a') ++byte;
        while (pair + 1 < size && (page[from + pair] != 'a' || page[from + pair + 1] != 'b')) ++pair;
        if (pair + 1 >= size) pair = size;
        if (ld_find_byte(page + from, size, 'a') != byte || ld_find_pair(page + from, size, 'a', 'b') != pair) { CHECK(!"kernels agree"); break; }
    }
    CHECK(ld_find_byte("", 0, 'a') == 0 && ld_find_pair("ab", 1, 'a', 'b') == 1 && ld_find_pair("ab", 2, 'a', 'b') == 0);
    free(page);
}

static uint64_t kept(const char *text, size_t size, ld_filter f) {
    size_t at = 0;
    uint64_t n = 0;
    ld_game g;
    while (ld_next_game(text, size, &at, &g)) n += ld_filter_keeps(&f, &g);
    return n;
}
static ld_moves walk(const char *text) { return ld_walk_moves((ld_span){text, strlen(text)}); }

static void games(const char *data) {
    char path[LD_PATH];
    size_t size = 0, at = 0;
    snprintf(path, sizeof path, "%s/games.pgn", data);
    char *text = load(path, &size);
    CHECK(text && size > 2000);
    if (!text) return;
    ld_game g;
    static const unsigned speeds[] = {LD_BLITZ, LD_BULLET, LD_BLITZ, LD_BULLET, LD_RAPID, LD_BLITZ, LD_CLASSICAL, LD_BLITZ, LD_ULTRABULLET};
    static const uint32_t plies[] = {15, 4, 33, 6, 1, 2, 0, 5, 5};
    static const bool mates[] = {true, true, true, false, true, false, false, true, true};
    int n = 0;
    while (ld_next_game(text, size, &at, &g) && n < 9) {
        const ld_moves m = ld_walk_moves(g.moves);
        CHECK(ld_speed(&g) == speeds[n]);
        CHECK(m.plies == plies[n] && m.mate == mates[n]);
        ++n;
    }
    CHECK(n == 9 && at == size);
    CHECK(kept(text, size, (ld_filter){0}) == 9);
    CHECK(kept(text, size, (ld_filter){.without_speeds = LD_BULLET}) == 7);
    CHECK(kept(text, size, (ld_filter){.without_speeds = LD_BULLET | LD_ULTRABULLET}) == 6);
    CHECK(kept(text, size, (ld_filter){.without_speeds = LD_ALL_SPEEDS}) == 0);
    CHECK(kept(text, size, (ld_filter){.standard_only = true}) == 7);
    CHECK(kept(text, size, (ld_filter){.mate_only = true}) == 6);
    CHECK(kept(text, size, (ld_filter){.min_moves = 8}) == 2);
    CHECK(kept(text, size, (ld_filter){.min_moves = 9}) == 1);
    CHECK(kept(text, size, (ld_filter){.max_moves = 2}) == 4);
    CHECK(kept(text, size, (ld_filter){.min_moves = 3, .max_moves = 8}) == 4);
    CHECK(kept(text, size, (ld_filter){.min_moves = 17, .max_moves = 17, .mate_only = true, .standard_only = true, .without_speeds = LD_BULLET}) == 1);
    CHECK(kept(text, size, (ld_filter){.min_elo = 1900}) == 4);
    CHECK(kept(text, size, (ld_filter){.max_elo = 1700}) == 2);
    CHECK(kept(text, size, (ld_filter){.min_average = 1875, .max_average = 2000}) == 3);
    CHECK(kept(text, size, (ld_filter){.no_bots = true}) == 8);
    CHECK(kept(text, size, (ld_filter){.evaluated_only = true}) == 1);
    CHECK(kept(text, size, (ld_filter){.played_out_only = true}) == 8);

    CHECK(walk("1.e4 e5 2.Nf3?! $6 Nc6!! 1-0").plies == 4);
    CHECK(walk("1. e4 {a # 1. d4 } (1. d4 d5 (1... f5#)) e5 ; rest # of line\n2. Nf3 *").plies == 3 && !walk("1. e4 {#} *").mate);
    CHECK(walk("12... Qh4#").mate && walk("12... Qh4#!?").mate && walk("1. O-O 0-0 0-0-0").plies == 3);
    CHECK(walk("1. e4 {never closed").plies == 1 && walk("").plies == 0 && walk("1").plies == 0 && walk("((((").plies == 0);

    /* However the text is cut up, the sieve keeps the same games. */
    for (size_t piece = 1; piece < 400; piece += piece < 20 ? 1 : 37) {
        ld_error e;
        const ld_filter f = {.without_speeds = LD_BULLET | LD_ULTRABULLET, .standard_only = true, .mate_only = true};
        ld_sieve *s = ld_sieve_create(&f, 0);
        ld_output *o = ld_output_create("sieve.pgn", &e);
        CHECK(s && o);
        if (!s || !o) break;
        for (size_t i = 0; i < size; i += piece) CHECK(ld_sieve_feed(s, text + i, size - i < piece ? size - i : piece, o, &e) == LD_OK);
        CHECK(ld_sieve_finish(s, piece % 2 == 1, o, &e) == LD_OK);
        /* Cut short, the last game does not count. */
        CHECK(ld_sieve_read(s) == (piece % 2 == 1 ? 9u : 8u) && ld_sieve_kept(s) == 3);
        ld_sieve_destroy(s);
        ld_output_discard(o);
    }
    /* Damaged text is read without harm. */
    char *hurt = malloc(size);
    for (int round = 0; hurt && round < 400; ++round) {
        memcpy(hurt, text, size);
        for (int i = 0; i < 30; ++i) hurt[(roll() * 32768u + roll()) % size] = "[]{}()\"\n #;%*\\0"[roll() % 15];
        const size_t cut = (roll() * 32768u + roll()) % size;
        char *exact = malloc(cut + 1);      /* so that a debug heap notices reading past the end */
        if (!exact) break;
        memcpy(exact, hurt, cut);
        kept(exact, cut, (ld_filter){.min_moves = 1, .mate_only = true, .standard_only = true, .no_bots = true, .evaluated_only = round % 2, .min_elo = 1});
        free(exact);
    }
    free(hurt);
    free(text);
}

static bool same_text(const char *path, const char *begins, size_t lines) {
    size_t size = 0, n = 0;
    char *text = load(path, &size);
    if (!text) return false;
    for (size_t i = 0; i < size; ++i) n += text[i] == '\n';
    const bool good = !strncmp(text, begins, strlen(begins)) && n == lines;
    if (!good) printf("%s has %zu lines:\n%.700s\n", path, n, text);
    free(text);
    return good;
}
static int calls;
static bool stop(void *context, uint64_t done, uint64_t total, uint64_t count) { (void)context; (void)done; (void)total; (void)count; ++calls; return false; }

static void files(const char *data) {
    char from[LD_PATH];
    ld_error e = {""};
    ld_summary s;
    static const char *const names[] = {"games.pgn.zst", "frames.pgn.zst", "puzzles.csv.zst", "evals.jsonl.zst"};
    for (int i = 0; i < 4; ++i) { snprintf(from, sizeof from, "%s/%s", data, names[i]); copy(from, names[i]); }
    static const char *const old[] = {"games_filtered.pgn", "games_filtered (2).pgn", "frames_filtered.pgn", "puzzles_filtered.csv", "puzzles.json", "puzzles.pgn", "puzzles_filtered.pgn", "evals.csv", "evals_best.jsonl", "evals_filtered.jsonl", "short_filtered.pgn"};
    for (size_t i = 0; i < sizeof old / sizeof *old; ++i) remove(old[i]);

    CHECK(ld_unpack("games.pgn.zst", NULL, NULL, &s, &e) == LD_OK && s.read == 9 && !strcmp(s.output, "games.pgn"));
    size_t a = 0, b = 0;
    snprintf(from, sizeof from, "%s/games.pgn", data);
    char *x = load(from, &a), *y = load("games.pgn", &b);
    CHECK(x && y && a == b && !memcmp(x, y, a) && s.size == a);
    free(x);
    free(y);
    CHECK(ld_unpack("frames.pgn.zst", NULL, NULL, &s, &e) == LD_OK && s.read == 9 && s.size == a);
    CHECK(ld_unpack("puzzles.csv.zst", NULL, NULL, &s, &e) == LD_OK && s.read == 4);
    CHECK(ld_unpack("evals.jsonl.zst", NULL, NULL, &s, &e) == LD_OK && s.read == 4);

    const ld_filter f = {.min_moves = 3, .mate_only = true, .standard_only = true, .without_speeds = LD_BULLET | LD_ULTRABULLET};
    CHECK(ld_filter_file("games.pgn.zst", &f, NULL, NULL, &s, &e) == LD_OK && s.read == 9 && s.kept == 3 && !strcmp(s.output, "games_filtered.pgn"));
    CHECK(ld_filter_file("games.pgn", &f, NULL, NULL, &s, &e) == LD_OK && s.kept == 3 && !strcmp(s.output, "games_filtered (2).pgn"));
    CHECK(ld_filter_file("frames.pgn.zst", &f, NULL, NULL, &s, &e) == LD_OK && s.kept == 3);
    CHECK(ld_count_file("games.pgn.zst", &f, NULL, NULL, &s, &e) == LD_OK && s.read == 9 && s.kept == 3 && !*s.output);
    const ld_filter none = {.min_elo = 3500};
    CHECK(ld_filter_file("games.pgn.zst", &none, NULL, NULL, &s, &e) == LD_OK && s.kept == 0 && s.read == 9 && !*s.output);
    CHECK(ld_filter_file("games.pgn.zst", &f, stop, NULL, &s, &e) == LD_CANCELLED && calls == 1 && !*s.output);
    CHECK(ld_filter_file("nowhere.pgn.zst", &f, NULL, NULL, &s, &e) == LD_FAILED && strstr(e.text, "nowhere.pgn.zst"));
    CHECK(ld_filter_file("puzzles.csv.zst", &f, NULL, NULL, &s, &e) == LD_FAILED);

    /* A file that breaks off, and one that is something else */
    size_t size = 0;
    char *packed = load("games.pgn.zst", &size);
    FILE *out = fopen("short.pgn.zst", "wb");
    if (out && packed) fwrite(packed, 1, size / 2, out);
    if (out) fclose(out);
    CHECK(ld_filter_file("short.pgn.zst", &f, NULL, NULL, &s, &e) == LD_FAILED && strstr(e.text, "breaks off") && !fopen("short_filtered.pgn", "rb"));
    for (int i = 0; packed && i < 40; ++i) {
        out = fopen("short.pgn.zst", "wb");
        if (!out) break;
        const size_t at = roll() % size;
        const char was = packed[at];
        packed[at] = (char)(was ^ (1 << roll() % 8));
        fwrite(packed, 1, size, out);
        packed[at] = was;
        fclose(out);
        if (ld_filter_file("short.pgn.zst", &f, NULL, NULL, &s, &e) == LD_OK && *s.output) remove(s.output);
    }
    free(packed);

    const ld_puzzle_options fork = {.min_popularity = -100, .themes_any = "pin, Fork", .max_rating = 2500};
    CHECK(ld_puzzles("puzzles.csv.zst", &fork, NULL, NULL, &s, &e) == LD_OK && s.kept == 1 && s.unreadable == 1 && same_text(s.output, "PuzzleId,FEN", 2));
    const ld_puzzle_options json = {.format = LD_JSON, .min_popularity = -100};
    CHECK(ld_puzzles("puzzles.csv.zst", &json, NULL, NULL, &s, &e) == LD_OK && s.kept == 3 && same_text(s.output, "[\n{\"PuzzleId\":\"00sHx\",\"FEN\":\"q3k1nr/1pp1nQpp/3p4/1P2p3/4P3/B1PP1b2/B5PP/5K2 b k - 0 17\",\"Moves\":[\"e8d7\",\"a2e6\"", 5));
    ld_puzzle_options pgn = {.format = LD_PGN, .min_popularity = -100, .opening = "italian game"};
    CHECK(ld_puzzles("puzzles.csv.zst", &pgn, NULL, NULL, &s, &e) == LD_OK && s.kept == 1);
    x = load(s.output, &size);
    CHECK(x && strstr(x, "18. Be6+ Kd8 19. Qf8# *") && strstr(x, "[FEN \"q5nr/1ppknQpp/3p4/1P2p3/4P3/B1PP1b2/B5PP/5K2 w - - 1 18\"]") && strstr(x, "[Opening \"Italian Game Classical Variation\"]"));
    free(x);
    remove(s.output);
    pgn.with_first_move = true;
    CHECK(ld_puzzles("puzzles.csv.zst", &pgn, NULL, NULL, &s, &e) == LD_OK);
    x = load(s.output, &size);
    CHECK(x && strstr(x, "17... Kd7 18. Be6+ Kd8 19. Qf8# *"));
    free(x);
    CHECK(ld_puzzles_plain(&(ld_puzzle_options){.min_popularity = -100}) && !ld_puzzles_plain(&json) && !ld_puzzles_plain(&fork));

    CHECK(ld_evaluations("evals.jsonl.zst", &(ld_eval_options){.format = LD_EVAL_CSV}, NULL, NULL, &s, &e) == LD_OK && s.kept == 2 && s.unreadable == 1 &&
          same_text(s.output, "fen,depth,knodes,cp,mate,best_move,line\n2bq1rk1/pr3ppn/1p2p3/7P/2pP1B1P/2P5/PPQ2PB1/R3R1K1 w - -,36,206765,311,,g2e4,g2e4 f7f5 e4b7\n8/8/8/8/8/2k5/1q6/K7 w - -,20,5,,-1,a1b2,a1b2\n", 3));
    CHECK(ld_evaluations("evals.jsonl.zst", &(ld_eval_options){.format = LD_EVAL_BEST, .max_pieces = 5}, NULL, NULL, &s, &e) == LD_OK && s.kept == 1 &&
          same_text(s.output, "{\"fen\":\"8/8/8/8/8/2k5/1q6/K7 w - -\",\"depth\":20,\"knodes\":5,\"mate\":-1,\"line\":\"a1b2\"}\n", 1));
    CHECK(ld_evaluations("evals.jsonl.zst", &(ld_eval_options){.min_depth = 35}, NULL, NULL, &s, &e) == LD_OK && s.kept == 1 &&
          same_text(s.output, "{\"fen\":\"2bq1rk1/pr3ppn/1p2p3/7P/2pP1B1P/2P5/PPQ2PB1/R3R1K1 w - -\",\"evals\":[{\"pvs\":[{\"cp\":311,\"line\":\"g2e4 f7f5 e4b7\"}],\"knodes\":206765,\"depth\":36}]}\n", 1));

    ld_output *o = ld_output_create("cut.txt", &e);
    CHECK(o && !ld_output_write(o, "one\ntwo\n", 8, &e) && !ld_output_cut(o, 4, &e) && !ld_output_write(o, "3\n", 2, &e) && ld_output_size(o) == 6 && !ld_output_commit(o, &e));
    CHECK(same_text("cut.txt", "one\n3\n", 2));
    CHECK(!ld_output_create("no/such/folder/x.txt", &e) && *e.text);
}

static uint64_t perft(const ld_board *b, int depth) {
    ld_move moves[256];
    const size_t n = ld_board_legal(b, moves);
    if (depth == 1) return n;
    uint64_t all = 0;
    for (size_t i = 0; i < n; ++i) { ld_board after = *b; ld_board_play(&after, moves[i]); all += perft(&after, depth - 1); }
    return all;
}
static void chess(void) {
    static const struct { const char *fen; int depth; uint64_t nodes; } known[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 3, 8902},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4, 43238},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3, 9467},
        {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379}};
    for (size_t i = 0; i < sizeof known / sizeof *known; ++i) {
        ld_board b;
        char fen[100];
        CHECK(ld_board_read(&b, known[i].fen, strlen(known[i].fen)));
        ld_board_fen(&b, fen);
        CHECK(!strcmp(fen, known[i].fen));
        CHECK(perft(&b, known[i].depth) == known[i].nodes);
    }
    ld_board b;
    CHECK(!ld_board_read(&b, "8/8 w", 5) && !ld_board_read(&b, "", 0) && !ld_board_read(&b, "9/8/8/8/8/8/8/8 w", 17) && !ld_board_read(&b, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNRR w", 46));
    ld_error e;
    uint64_t count;
    const char *tables[5] = {"eco\tname\tpgn\nA00\tAmar Opening\t1. Nh3\n", "eco\tname\tpgn\nB00\tKing's \"Pawn\"\t1. e4\nB02\tAlekhine\t1. e4 Nf6 2. e5 d5", "eco\tname\tpgn\n", "eco\tname\tpgn\n", "eco\tname\tpgn\n"};
    ld_output *o = ld_output_create("openings.tsv", &e);
    CHECK(o && !ld_openings(tables, LD_CSV, o, &count, &e) && count == 3 && !ld_output_commit(o, &e));
    /* The en passant square shows only where there is something to capture. */
    CHECK(same_text("openings.tsv", "eco\tname\tpgn\tuci\tepd\nA00\tAmar Opening\t1. Nh3\tg1h3\trnbqkbnr/pppppppp/8/8/8/7N/PPPPPPPP/RNBQKB1R b KQkq -\nB00\tKing's \"Pawn\"\t1. e4\te2e4\trnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq -\nB02\tAlekhine\t1. e4 Nf6 2. e5 d5\te2e4 g8f6 e4e5 d7d5\trnbqkb1r/ppp1pppp/5n2/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6\n", 4));
    o = ld_output_create("openings.json", &e);
    CHECK(o && !ld_openings(tables, LD_JSON, o, &count, &e) && !ld_output_commit(o, &e) && same_text("openings.json", "[\n{\"eco\":\"A00\",", 5));
    tables[4] = "eco\tname\tpgn\nE00\tx\t1. Ke5\n";
    o = ld_output_create("openings.json", &e);
    CHECK(o && ld_openings(tables, LD_JSON, o, &count, &e) == LD_FAILED);
    ld_output_discard(o);
}

static bool plan_is(ld_kind kind, const char *id, const char *path) {
    ld_error e = {""};
    ld_request r;
    const bool good = ld_plan(&(ld_export){.kind = kind, .id = id}, &r, &e) == LD_OK;
    const bool same = path ? good && !strncmp(r.path, path, strlen(path)) : !good && *e.text;
    if (!same) printf("%s gives %s%s\n", id, good ? r.path : e.text, good ? "" : " (refused)");
    ld_request_clear(&r);
    return same;
}
static void requests(void) {
    CHECK(plan_is(LD_USER_GAMES, " thibault ", "/api/games/user/thibault?clocks=false"));
    CHECK(plan_is(LD_USER_GAMES, "https://lichess.org/@/Dr-Nykterstein/all", "/api/games/user/Dr-Nykterstein?"));
    CHECK(plan_is(LD_USER_GAMES, "@thibault", "/api/games/user/thibault?"));
    CHECK(plan_is(LD_USER_GAMES, "", NULL) && plan_is(LD_USER_GAMES, "a/../b", NULL) && plan_is(LD_USER_GAMES, "x?y=1&z", NULL) && plan_is(LD_USER_GAMES, "https://lichess.org/abc", NULL));
    CHECK(plan_is(LD_ARENA_GAMES, "https://lichess.org/tournament/abcdEF12?page=2", "/api/tournament/abcdEF12/games"));
    CHECK(plan_is(LD_SWISS_GAMES, "j8rtJ5GL", "/api/swiss/j8rtJ5GL/games") && plan_is(LD_SWISS_REPORT, "lichess.org/swiss/j8rtJ5GL", "/swiss/j8rtJ5GL.trf"));
    CHECK(plan_is(LD_STUDY, "https://lichess.org/study/abcdefgh/12345678", "/api/study/abcdefgh.pgn") && plan_is(LD_STUDY_CHAPTER, "https://lichess.org/study/abcdefgh/12345678", "/api/study/abcdefgh/12345678.pgn"));
    CHECK(plan_is(LD_STUDY_CHAPTER, "abcdefgh", NULL) && plan_is(LD_STUDY, "https://lichess.org/swiss/abcdefgh", NULL));
    CHECK(plan_is(LD_USER_STUDIES, "thibault", "/api/study/by/thibault/export.pgn"));
    CHECK(plan_is(LD_BROADCAST, "https://lichess.org/broadcast/some-name/abcdefgh", "/api/broadcast/abcdefgh.pgn"));
    CHECK(plan_is(LD_BROADCAST_ROUND, "https://lichess.org/broadcast/some-name/round-1/abcdefgh/12345678", "/api/broadcast/round/abcdefgh.pgn") && plan_is(LD_BROADCAST_ROUND, "https://lichess.org/broadcast/some-name/abcdefgh", NULL));
    ld_error e;
    ld_request r;
    CHECK(!ld_plan(&(ld_export){.kind = LD_BROADCAST, .id = "https://lichess.org/broadcast/x/round-1/abcdefgh"}, &r, &e) && !strcmp(r.round, "abcdefgh") && !*r.path);
    ld_request_clear(&r);
    CHECK(!ld_plan(&(ld_export){.kind = LD_GAMES_BY_ID, .id = "TJxUmbWK, https://lichess.org/4OtIh2ohabcd\nTJxUmbWK https://lichess.org/game/12345678"}, &r, &e) && r.expected == 3 && !strcmp(r.ids, "TJxUmbWK,4OtIh2oh,12345678"));
    ld_request_clear(&r);
    char many[9 * 301 + 1] = "";
    for (int i = 0; i < 301; ++i) snprintf(many + 9 * i, 10, "game%04d ", i);
    CHECK(!ld_plan(&(ld_export){.kind = LD_GAMES_BY_ID, .id = many}, &r, &e) && r.expected == 301 && strchr(r.ids, '\n') == r.ids + 300 * 9 - 1);
    ld_request_clear(&r);
    CHECK(!ld_plan(&(ld_export){.kind = LD_USER_GAMES, .id = "abc", .opponent = "def", .perfs = "blitz,rapid", .since = 5, .until = 9, .max = 10, .rated = LD_YES, .white = LD_NO, .ascending = LD_YES, .clocks = true}, &r, &e) &&
          !strcmp(r.path, "/api/games/user/abc?vs=def&rated=true&perfType=blitz,rapid&color=black&since=5&until=9&max=10&sort=dateAsc&clocks=true&evals=false&opening=false"));
    CHECK(ld_plan(&(ld_export){.kind = LD_USER_GAMES, .id = "abc", .since = 9, .until = 5}, &r, &e) == LD_FAILED && ld_plan(&(ld_export){.kind = LD_KINDS}, &r, &e) == LD_FAILED);
    char perfs[256];
    CHECK(ld_perfs_for(&(ld_filter){0}, NULL, perfs) && !*perfs);
    CHECK(ld_perfs_for(&(ld_filter){.without_speeds = LD_BULLET | LD_ULTRABULLET, .standard_only = true}, NULL, perfs) && !strcmp(perfs, "blitz,rapid,classical,correspondence"));
    CHECK(ld_perfs_for(&(ld_filter){.without_speeds = LD_BULLET}, "bullet,blitz", perfs) && !strcmp(perfs, "blitz") && !ld_perfs_for(&(ld_filter){.without_speeds = LD_BULLET}, "bullet", perfs));
}

static void catalog(void) {
    static const char page[] =
        "<section id=\"puzzles\"><p><strong>6,217,718</strong> chess puzzles</section><section id=\"evals\"><strong>418,731,891</strong></section>"
        "<table><tr><th>Month</th></tr><tr><td>2014 - July</td><td class=\"right\">626 kB</td><td class=\"right\">5,239</td><td><a href=\"kingOfTheHill/lichess_db_kingOfTheHill_rated_2014-07.pgn.zst\">x</a> <a href=\"kingOfTheHill/lichess_db_kingOfTheHill_rated_2014-07.pgn.zst.torrent\">t</a></td></tr>"
        "<tr><td>2026 - August</td><td>31 MB</td><td>48,940</td><td><a href=\"https://lichess.org/broadcast/calendar/2026/08\">c</a></td><td><a href=\"broadcast/lichess_db_broadcast_2026-08.pgn.zip\">z</a><a href=\"broadcast/lichess_db_broadcast_2026-08.pgn.zst\">x</a></td></tr>"
        "<tr><td>2026 - August</td><td>30.1 GB</td><td>91,912,325</td><td><a href=\"standard/lichess_db_standard_rated_2026-08.pgn.zst\">x</a></td></tr>"
        "<tr><td>2026 - September</td><td>29.2 GB</td><td>89,616,462</td><td><a href=\"standard/lichess_db_standard_rated_2026-09.pgn.zst\">x</a></td></tr>"
        "<tr><td>bad</td><td>1 GB</td><td>1</td><td><a href=\"../lichess_db_2026-09.pgn.zst\">x</a><a href=\"standard/..\\x_2026-09.pgn.zst\">x</a></td></tr></table>";
    ld_catalog *c = ld_catalog_create();
    CHECK(c && ld_catalog_read_page(c, page) && c->count == 3 && c->puzzles == 6217718 && c->evaluations == 418731891);
    if (!c || c->count != 3) return;
    CHECK(!strcmp(c->sets[0].id, "standard") && c->sets[0].count == 2 && !strcmp(c->sets[0].files[0].month, "2026-09") && c->sets[0].files[0].size == 29200000000 && c->sets[0].files[0].games == 89616462);
    CHECK(!strcmp(c->sets[1].title, "King of the Hill") && c->sets[1].files[0].size == 626000 && c->sets[2].group == LD_BROADCASTS);
    ld_catalog_destroy(c);
    c = ld_catalog_create();
    CHECK(c && !ld_catalog_read_page(c, "<html>nothing</html>") && ld_catalog_read_lists(c, "standard", "https://x/standard/lichess_db_standard_rated_2013-02.pgn.zst\nhttps://x/standard/lichess_db_standard_rated_2013-01.pgn.zst\n", "lichess_db_standard_rated_2013-01.pgn.zst 121332\n") && c->sets[0].files[1].games == 121332);
    ld_catalog_destroy(c);
    for (size_t n = 0; n < sizeof page; n += 7) {        /* cut anywhere */
        char *cut = malloc(n + 1);
        if (!cut) break;
        memcpy(cut, page, n);
        cut[n] = 0;
        c = ld_catalog_create();
        if (c) ld_catalog_read_page(c, cut);
        ld_catalog_destroy(c);
        free(cut);
    }
    char hex[65];
    const char *list = "aa40b3671fa3cf1072eb182892cd90b0e1e003a4a5943492f64b77e7f3fd1635  a.zst\nBA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD *abc\n";
    CHECK(ld_checksum_in(list, "abc", hex) && !ld_checksum_in(list, "zst", hex));
    ld_checksum_in(list, "abc", hex);
    char sum[65];
    ld_sha256 *h = ld_sha256_create();
    CHECK(h && ld_sha256_add(h, "ab", 2) && ld_sha256_add(h, "c", 1) && ld_sha256_finish(h, sum) && !strcmp(sum, hex));
    ld_sha256_destroy(h);
    CHECK(ld_safe_name("a_b-1.zst") && !ld_safe_name("..\\x") && !ld_safe_name("a/b") && !ld_safe_name(".x") && !ld_safe_name(""));
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    (void)_mkdir(argv[2]);
    if (_chdir(argv[2])) return 2;
    kernels(!strcmp(argv[3], "assembly"));
    games(argv[1]);
    files(argv[1]);
    chess();
    requests();
    catalog();
    printf("%d of %d checks failed.\n", bad, checks);
    return bad != 0;
}
