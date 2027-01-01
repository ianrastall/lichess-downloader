/* Lines of the puzzles and the evaluations, in every format */
#define ld_sieve_create here_sieve_create
#define ld_sieve_destroy here_sieve_destroy
#define ld_sieve_read here_sieve_read
#define ld_sieve_kept here_sieve_kept
#define ld_sieve_feed here_sieve_feed
#define ld_sieve_finish here_sieve_finish
#define ld_count_file here_count_file
#define ld_filter_file here_filter_file
#define ld_unpack here_unpack
#define ld_puzzles here_puzzles
#define ld_puzzles_plain here_puzzles_plain
#define ld_evaluations here_evaluations
#define ld_evaluations_plain here_evaluations_plain
#include "../../core/work.c"
int fuzz_one(const uint8_t *d, size_t n) {
    if (n < 3) return 0;
    char *own = malloc(n - 2);
    memcpy(own, d + 2, n - 2);
    const ld_span line = {own, n - 2};
    ld_use_assembly(d[1] & 1);
    ld_text out = {0};
    uint64_t unreadable = 0;
    if (d[0] & 1) {
        puzzles p = {{.format = (ld_table)(d[0] / 2 % 3), .min_rating = d[1] & 2 ? 900 : 0, .min_popularity = d[1] & 4 ? 0 : -100, .themes_any = d[1] & 8 ? "mate fork" : NULL, .themes_none = d[1] & 16 ? "long" : "",
            .with_first_move = d[1] & 32}, "Sicilian"};
        puzzle(&p, line, &out, &unreadable);
    } else {
        ld_eval_options o = {(ld_eval_format)(d[0] / 2 % 3), d[1] & 2 ? 20 : 0, d[1] & 4 ? 12 : 0};
        evaluation(&o, line, &out, &unreadable);
    }
    ld_text_free(&out);
    free(own);
    return 0;
}
