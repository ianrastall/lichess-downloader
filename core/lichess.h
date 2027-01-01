/* The engine of Lichess Downloader: reading and filtering games, unpacking, tables, catalogue, addresses.
 *
 * Text and paths are UTF-8. Nothing here uses the network. Functions may be called from any thread;
 * an object belongs to one thread at a time. What a function returns as an object is given back to
 * the function named for it. Nothing throws, and no memory changes owner silently. */
#ifndef LICHESS_H
#define LICHESS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define LD_PATH 1024

typedef enum ld_result { LD_OK, LD_CANCELLED, LD_FAILED } ld_result;
typedef struct ld_error { char text[512]; } ld_error;
/* How far work has come; total 0 when unknown. Returning false cancels. */
typedef bool (*ld_progress)(void *context, uint64_t done, uint64_t total, uint64_t count);

const char *ld_version(void);

/* ---- Kernels. The assembly is used when processor and Windows allow it; ld_use_assembly(false) forces C. */
bool ld_use_assembly(bool wanted);      /* returns whether it is in use now */
size_t ld_find_byte(const void *data, size_t size, uint8_t byte);               /* size when there is none */
size_t ld_find_pair(const void *data, size_t size, uint8_t first, uint8_t second);

/* ---- SHA-256, by Windows */
typedef struct ld_sha256 ld_sha256;
ld_sha256 *ld_sha256_create(void);
bool ld_sha256_add(ld_sha256 *hash, const void *data, size_t size);
bool ld_sha256_finish(ld_sha256 *hash, char hex[65]);    /* then starts afresh */
void ld_sha256_destroy(ld_sha256 *hash);
/* Finds a file in a list as sha256sum writes it. */
bool ld_checksum_in(const char *list, const char *name, char hex[65]);

/* ---- Games */
typedef struct ld_span { const char *at; size_t size; } ld_span;
typedef struct ld_game { ld_span raw, tags, moves; } ld_game;
typedef struct ld_moves { uint32_t plies; bool mate; } ld_moves;

enum { LD_ULTRABULLET = 1, LD_BULLET = 2, LD_BLITZ = 4, LD_RAPID = 8, LD_CLASSICAL = 16, LD_CORRESPONDENCE = 32, LD_ALL_SPEEDS = 63 };

/* What a game has to be like to be kept. Zero and false: not asked about. */
typedef struct ld_filter {
    uint32_t min_elo, max_elo;              /* of both players; without a rating a player fits neither */
    uint32_t min_average, max_average;
    uint32_t min_moves, max_moves;          /* full moves on the main line */
    uint32_t without_speeds;                /* LD_BULLET and so on */
    bool standard_only;                     /* no variants and no other starting positions */
    bool mate_only;                         /* the last move on the main line is checkmate */
    bool no_bots, evaluated_only, played_out_only;
} ld_filter;

bool ld_filter_is_empty(const ld_filter *filter);
/* The next game at or after *from, which moves past it. False when there is none. */
bool ld_next_game(const char *text, size_t size, size_t *from, ld_game *game);
bool ld_tag(const ld_game *game, const char *name, ld_span *value);
ld_moves ld_walk_moves(ld_span moves);
unsigned ld_speed(const ld_game *game);     /* one of the speeds, or 0 when it cannot be told */
bool ld_filter_keeps(const ld_filter *filter, const ld_game *game);

/* ---- Files that take their name only once they are complete */
typedef struct ld_output ld_output;
ld_output *ld_output_create(const char *path, ld_error *error);
ld_result ld_output_write(ld_output *output, const void *data, size_t size, ld_error *error);
ld_result ld_output_cut(ld_output *output, uint64_t size, ld_error *error);
uint64_t ld_output_size(const ld_output *output);
ld_result ld_output_commit(ld_output *output, ld_error *error);     /* the object is gone either way */
void ld_output_discard(ld_output *output);
/* "a.pgn", or "a (2).pgn" and so on when that is there already. */
bool ld_free_name(const char *wanted, char out[LD_PATH]);
uint64_t ld_free_space(const char *folder);     /* UINT64_MAX when it cannot be told */

/* ---- Filtering text that arrives in pieces. Without an output it only counts.
 * After limit games the rest is left alone; 0 for no limit. */
typedef struct ld_sieve ld_sieve;
ld_sieve *ld_sieve_create(const ld_filter *filter, uint64_t limit);
ld_result ld_sieve_feed(ld_sieve *sieve, const void *data, size_t size, ld_output *output, ld_error *error);
/* The end of the text. If it broke off, the last game is not whole and is left out. */
ld_result ld_sieve_finish(ld_sieve *sieve, bool whole, ld_output *output, ld_error *error);
uint64_t ld_sieve_read(const ld_sieve *sieve);
uint64_t ld_sieve_kept(const ld_sieve *sieve);
void ld_sieve_destroy(ld_sieve *sieve);

/* ---- Work on files of the open database. Packed (.zst) or not. */
typedef struct ld_summary {
    char output[LD_PATH];           /* empty when nothing passed and so nothing was made */
    uint64_t read, kept, size, unreadable;
} ld_summary;

typedef enum ld_table { LD_CSV, LD_JSON, LD_PGN } ld_table;
typedef struct ld_puzzle_options {
    ld_table format;
    int32_t min_rating, max_rating, max_deviation, min_plays;       /* 0: not asked about */
    int32_t min_popularity;         /* -100 or less: not asked about */
    const char *themes_any, *themes_none, *opening;                 /* may be null; themes with spaces or commas between */
    bool with_first_move;           /* PGN starts with the opponent's move */
} ld_puzzle_options;
typedef enum ld_eval_format { LD_EVAL_ALL, LD_EVAL_BEST, LD_EVAL_CSV } ld_eval_format;
typedef struct ld_eval_options { ld_eval_format format; uint32_t min_depth, max_pieces; } ld_eval_options;

ld_result ld_unpack(const char *source, ld_progress progress, void *context, ld_summary *summary, ld_error *error);
ld_result ld_filter_file(const char *source, const ld_filter *filter, ld_progress progress, void *context, ld_summary *summary, ld_error *error);
ld_result ld_count_file(const char *source, const ld_filter *filter, ld_progress progress, void *context, ld_summary *summary, ld_error *error);      /* makes no file */
ld_result ld_puzzles(const char *source, const ld_puzzle_options *options, ld_progress progress, void *context, ld_summary *summary, ld_error *error);
ld_result ld_evaluations(const char *source, const ld_eval_options *options, ld_progress progress, void *context, ld_summary *summary, ld_error *error);
bool ld_puzzles_plain(const ld_puzzle_options *options);
bool ld_evaluations_plain(const ld_eval_options *options);

/* ---- Openings: the five tables of lichess-org/chess-openings as one, with moves and positions worked out */
ld_result ld_openings(const char *const tables[5], ld_table format, ld_output *output, uint64_t *count, ld_error *error);

/* ---- What the open database has */
typedef struct ld_file { char name[128]; char month[8]; uint64_t size, games; } ld_file;     /* month "2026-09"; 0 unknown */
typedef enum ld_group { LD_STANDARD, LD_VARIANTS, LD_BROADCASTS } ld_group;
typedef struct ld_set { char id[40]; char title[40]; ld_group group; ld_file *files; size_t count, room; } ld_set;
typedef struct ld_catalog { ld_set sets[24]; size_t count; uint64_t puzzles, evaluations; } ld_catalog;
ld_catalog *ld_catalog_create(void);
void ld_catalog_destroy(ld_catalog *catalog);
bool ld_catalog_read_page(ld_catalog *catalog, const char *html);       /* false when it lists no files */
bool ld_catalog_read_lists(ld_catalog *catalog, const char *id, const char *list, const char *counts);
extern const char *const ld_set_ids[10];
bool ld_safe_name(const char *name);

/* ---- Requests to the Lichess API */
typedef enum ld_kind {
    LD_USER_GAMES, LD_GAMES_BY_ID, LD_ARENA_GAMES, LD_SWISS_GAMES, LD_SWISS_REPORT, LD_STUDY, LD_STUDY_CHAPTER,
    LD_USER_STUDIES, LD_BROADCAST, LD_BROADCAST_ROUND, LD_IMPORTS, LD_BOOKMARKS, LD_KINDS
} ld_kind;
typedef enum ld_choice { LD_ANY, LD_YES, LD_NO } ld_choice;
typedef struct ld_export {
    ld_kind kind;
    const char *id;                 /* a name, an ID or the address of its page; for LD_GAMES_BY_ID any number of them */
    const char *opponent, *player;  /* may be null */
    const char *perfs;              /* "blitz,rapid"; null for all */
    uint64_t since, until, max;     /* milliseconds since 1970; 0 for no limit */
    ld_choice rated, analysed, white, ascending;    /* white: LD_NO for black */
    bool lines;                     /* NDJSON instead of PGN */
    bool clocks, evals, opening, literate, accuracy, comments, variations;
} ld_export;
typedef struct ld_request {
    char path[1536];                /* with its query, to put after https://lichess.org */
    char name[96];                  /* a name for the file, without extension */
    char missing[160];              /* what to say to a 404 */
    char round[9];                  /* LD_BROADCAST by one of its rounds: ask for its broadcast first; path is empty */
    char *ids;                      /* for a POST: lines of up to 300 IDs with commas; from ld_request_clear */
    uint64_t expected;              /* games, when known */
    bool needs_token;
} ld_request;
ld_result ld_plan(const ld_export *wanted, ld_request *request, ld_error *error);
void ld_request_clear(ld_request *request);
/* The kinds of game to ask for so that little is sent that the filter drops; empty for all.
 * False when the filter leaves nothing of what was chosen. */
bool ld_perfs_for(const ld_filter *filter, const char *chosen, char out[256]);

#ifdef __cplusplus
}
#endif
#endif
