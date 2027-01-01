#ifndef LICHESS_INTERNAL_H
#define LICHESS_INTERNAL_H
#include "lichess.h"
#include <wchar.h>

ld_result ld_fail(ld_error *error, const char *format, ...);
ld_result ld_fail_system(ld_error *error, const char *doing, const char *path);    /* adds what Windows says */
wchar_t *ld_wide(const char *text);         /* free() */
const char *ld_base_name(const char *path);

/* Text that grows. After a failure it stays as it is and `failed` says so. */
typedef struct ld_text { char *at; size_t size, room; bool failed; } ld_text;
bool ld_text_reserve(ld_text *text, size_t more);
void ld_text_add(ld_text *text, const void *data, size_t size);
void ld_text_puts(ld_text *text, const char *string);
void ld_text_format(ld_text *text, const char *format, ...);
void ld_text_json(ld_text *text, const char *data, size_t size);       /* with quotes */
void ld_text_free(ld_text *text);

/* A file read and unpacked by a thread of its own, a few blocks ahead. */
typedef struct ld_stream ld_stream;
ld_stream *ld_stream_open(const char *path, ld_error *error);
/* Size 0 at the end. The data stays until the next call. */
ld_result ld_stream_next(ld_stream *stream, const char **data, size_t *size, ld_error *error);
uint64_t ld_stream_done(const ld_stream *stream);
uint64_t ld_stream_total(const ld_stream *stream);
void ld_stream_close(ld_stream *stream);

/* Chess */
typedef struct ld_move { uint8_t from, to; char promotion; } ld_move;        /* promotion: 0 or one of QRBN */
typedef struct ld_board {
    char squares[64];       /* a1 first; "PNBRQK" white, small letters black, 0 empty */
    bool black;             /* to move */
    uint8_t castling;
    int8_t en_passant;      /* -1 for none */
    uint32_t halfmoves, fullmoves;
} ld_board;
bool ld_board_read(ld_board *board, const char *fen, size_t size);
void ld_board_fen(const ld_board *board, char out[100]);
void ld_board_epd(const ld_board *board, char out[100]);
size_t ld_board_legal(const ld_board *board, ld_move moves[256]);
bool ld_board_play_uci(ld_board *board, const char *text, size_t size, ld_move *played);
bool ld_board_play_san(ld_board *board, const char *text, size_t size, ld_move *played);
void ld_board_play(ld_board *board, ld_move move);
void ld_board_san(const ld_board *board, ld_move move, char out[12]);
void ld_move_uci(ld_move move, char out[6]);

static inline bool ld_is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static inline bool ld_is_digit(char c) { return c >= '0' && c <= '9'; }
static inline char ld_lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static inline bool ld_is_letter(char c) { c = ld_lower(c); return c >= 'a' && c <= 'z'; }
bool ld_same(ld_span a, const char *b);         /* whatever the case */

size_t ld_find_byte_avx2(const void *data, size_t size, uint8_t byte);
size_t ld_find_pair_avx2(const void *data, size_t size, uint8_t first, uint8_t second);
#endif
