/* The rules of standard chess, as far as turning one notation into the other needs them. */
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WhiteShort = 1, WhiteLong = 2, BlackShort = 4, BlackLong = 8 };
static const int8_t KnightSteps[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
static const int8_t Lines[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};      /* rook, then bishop */

static int at(int file, int rank) { return file >= 0 && file < 8 && rank >= 0 && rank < 8 ? rank * 8 + file : -1; }
static bool is_black(char piece) { return piece >= 'a'; }
static char kind(char piece) { return piece >= 'a' ? (char)(piece - 32) : piece; }
static char piece_of(char role, bool black) { return black ? (char)(role + 32) : role; }

bool ld_board_read(ld_board *b, const char *fen, size_t size) {
    size_t i = 0;
    int rank = 7, file = 0, kings[2] = {0, 0};
    memset(b, 0, sizeof *b);
    for (; i < size && fen[i] != ' '; ++i) {
        const char c = fen[i];
        if (c == '/') {
            if (file != 8 || !rank) return false;
            --rank;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return false;
        } else {
            if (file > 7 || !c || !strchr("PNBRQKpnbrqk", c)) return false;
            if (kind(c) == 'K') ++kings[is_black(c)];
            b->squares[rank * 8 + file++] = c;
        }
    }
    if (rank || file != 8 || kings[0] != 1 || kings[1] != 1 || size - i < 2) return false;
    ++i;
    if (fen[i] != 'w' && fen[i] != 'b') return false;
    b->black = fen[i++] == 'b';
    b->en_passant = -1;
    b->fullmoves = 1;
    while (i < size && fen[i] == ' ') ++i;
    for (; i < size && fen[i] != ' '; ++i) {
        switch (fen[i]) {
        case 'K': b->castling |= WhiteShort; break;
        case 'Q': b->castling |= WhiteLong; break;
        case 'k': b->castling |= BlackShort; break;
        case 'q': b->castling |= BlackLong; break;
        case '-': break;
        default: return false;
        }
    }
    /* Only with king and rook at home. */
    if (b->squares[4] != 'K' || b->squares[7] != 'R') b->castling &= ~WhiteShort;
    if (b->squares[4] != 'K' || b->squares[0] != 'R') b->castling &= ~WhiteLong;
    if (b->squares[60] != 'k' || b->squares[63] != 'r') b->castling &= ~BlackShort;
    if (b->squares[60] != 'k' || b->squares[56] != 'r') b->castling &= ~BlackLong;
    while (i < size && fen[i] == ' ') ++i;
    if (i < size && fen[i] != '-') {
        if (size - i < 2 || fen[i] < 'a' || fen[i] > 'h' || (fen[i + 1] != '3' && fen[i + 1] != '6')) return false;
        b->en_passant = (int8_t)at(fen[i] - 'a', fen[i + 1] - '1');
        ++i;
    }
    ++i;
    uint32_t *const counters[2] = {&b->halfmoves, &b->fullmoves};
    for (int n = 0; n < 2; ++n) {
        uint32_t value = 0;
        bool some = false;
        while (i < size && fen[i] == ' ') ++i;
        for (; i < size && ld_is_digit(fen[i]) && value < 100000; ++i, some = true) value = value * 10 + (uint32_t)(fen[i] - '0');
        if (some) *counters[n] = value;
    }
    if (!b->fullmoves) b->fullmoves = 1;
    return true;
}

static size_t write_position(const ld_board *b, int en_passant, char out[100]) {
    size_t n = 0;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const char p = b->squares[rank * 8 + file];
            if (!p) { ++empty; continue; }
            if (empty) out[n++] = (char)('0' + empty);
            empty = 0;
            out[n++] = p;
        }
        if (empty) out[n++] = (char)('0' + empty);
        if (rank) out[n++] = '/';
    }
    out[n++] = ' ';
    out[n++] = b->black ? 'b' : 'w';
    out[n++] = ' ';
    if (!b->castling) out[n++] = '-';
    for (int i = 0; i < 4; ++i) if (b->castling & 1 << i) out[n++] = "KQkq"[i];
    out[n++] = ' ';
    if (en_passant < 0) out[n++] = '-';
    else { out[n++] = (char)('a' + en_passant % 8); out[n++] = (char)('1' + en_passant / 8); }
    out[n] = 0;
    return n;
}
void ld_board_fen(const ld_board *b, char out[100]) {
    const size_t n = write_position(b, b->en_passant, out);
    snprintf(out + n, 100 - n, " %u %u", b->halfmoves, b->fullmoves);
}
/* With the en passant square only when a pawn may in fact capture there. */
void ld_board_epd(const ld_board *b, char out[100]) {
    ld_move moves[256];
    bool possible = false;
    if (b->en_passant >= 0) for (size_t i = ld_board_legal(b, moves); i--;) possible |= moves[i].to == b->en_passant && kind(b->squares[moves[i].from]) == 'P';
    write_position(b, possible ? b->en_passant : -1, out);
}

static bool attacked(const ld_board *b, int square, bool by_black) {
    const int file = square % 8, rank = square / 8, behind = by_black ? rank + 1 : rank - 1;
    for (int side = -1; side <= 1; side += 2) {
        const int s = at(file + side, behind);
        if (s >= 0 && b->squares[s] == piece_of('P', by_black)) return true;
    }
    for (int i = 0; i < 8; ++i) {
        int s = at(file + KnightSteps[i][0], rank + KnightSteps[i][1]);
        if (s >= 0 && b->squares[s] == piece_of('N', by_black)) return true;
        for (int step = 1; (s = at(file + step * Lines[i][0], rank + step * Lines[i][1])) >= 0; ++step) {
            const char p = b->squares[s];
            if (!p) continue;
            if (is_black(p) == by_black && (kind(p) == 'Q' || kind(p) == (i < 4 ? 'R' : 'B') || (step == 1 && kind(p) == 'K'))) return true;
            break;
        }
    }
    return false;
}
static bool in_check(const ld_board *b, bool black) {
    for (int s = 0; s < 64; ++s) if (b->squares[s] == piece_of('K', black)) return attacked(b, s, !black);
    return false;
}

void ld_board_play(ld_board *b, ld_move m) {
    const char piece = b->squares[m.from];
    bool capture = b->squares[m.to] != 0;
    if (kind(piece) == 'P' && m.to == b->en_passant) {
        b->squares[m.from / 8 * 8 + m.to % 8] = 0;      /* the pawn taken stands beside the one that takes it */
        capture = true;
    }
    if (kind(piece) == 'K' && abs(m.to - m.from) == 2) {
        const int from = m.to > m.from ? m.from + 3 : m.from - 4, to = m.to > m.from ? m.from + 1 : m.from - 1;
        b->squares[to] = b->squares[from];
        b->squares[from] = 0;
    }
    b->squares[m.to] = m.promotion ? piece_of(m.promotion, b->black) : piece;
    b->squares[m.from] = 0;
    b->en_passant = kind(piece) == 'P' && abs(m.to - m.from) == 16 ? (int8_t)((m.from + m.to) / 2) : -1;
    const uint8_t touched[2] = {m.from, m.to};
    for (int i = 0; i < 2; ++i) {
        switch (touched[i]) {
        case 4: b->castling &= ~(WhiteShort | WhiteLong); break;
        case 7: b->castling &= ~WhiteShort; break;
        case 0: b->castling &= ~WhiteLong; break;
        case 60: b->castling &= ~(BlackShort | BlackLong); break;
        case 63: b->castling &= ~BlackShort; break;
        case 56: b->castling &= ~BlackLong; break;
        }
    }
    b->halfmoves = capture || kind(piece) == 'P' ? 0 : b->halfmoves + 1;
    b->fullmoves += b->black;
    b->black = !b->black;
}

static void add(const ld_board *b, ld_move moves[256], size_t *count, int from, int to, char promotion) {
    ld_board after = *b;
    const ld_move m = {(uint8_t)from, (uint8_t)to, promotion};
    ld_board_play(&after, m);
    if (*count < 256 && !in_check(&after, b->black)) moves[(*count)++] = m;
}
static void add_pawn(const ld_board *b, ld_move moves[256], size_t *count, int from, int to) {
    if (to / 8 != 0 && to / 8 != 7) { add(b, moves, count, from, to, 0); return; }
    for (int i = 0; i < 4; ++i) add(b, moves, count, from, to, "QRBN"[i]);
}
size_t ld_board_legal(const ld_board *b, ld_move moves[256]) {
    size_t n = 0;
    for (int from = 0; from < 64; ++from) {
        const char piece = b->squares[from];
        if (!piece || is_black(piece) != b->black) continue;
        const int file = from % 8, rank = from / 8;
        const char role = kind(piece);
        if (role == 'P') {
            const int forward = b->black ? -1 : 1;
            const int one = at(file, rank + forward);
            if (one >= 0 && !b->squares[one]) {
                add_pawn(b, moves, &n, from, one);
                const int two = at(file, rank + 2 * forward);
                if (rank == (b->black ? 6 : 1) && two >= 0 && !b->squares[two]) add(b, moves, &n, from, two, 0);
            }
            for (int side = -1; side <= 1; side += 2) {
                const int to = at(file + side, rank + forward);
                if (to >= 0 && (b->squares[to] ? is_black(b->squares[to]) != b->black : to == b->en_passant)) add_pawn(b, moves, &n, from, to);
            }
            continue;
        }
        for (int i = 0; i < 8; ++i) {
            if (role == 'N') {
                const int to = at(file + KnightSteps[i][0], rank + KnightSteps[i][1]);
                if (to >= 0 && (!b->squares[to] || is_black(b->squares[to]) != b->black)) add(b, moves, &n, from, to, 0);
                continue;
            }
            if ((role == 'R' && i >= 4) || (role == 'B' && i < 4)) continue;
            for (int step = 1; step < 8; ++step) {
                const int to = at(file + step * Lines[i][0], rank + step * Lines[i][1]);
                if (to < 0 || (b->squares[to] && is_black(b->squares[to]) == b->black)) break;
                add(b, moves, &n, from, to, 0);
                if (b->squares[to] || role == 'K') break;
            }
        }
        if (role == 'K' && from == (b->black ? 60 : 4) && !attacked(b, from, !b->black)) {
            const int rights = b->black ? b->castling >> 2 : b->castling;
            if (rights & WhiteShort && !b->squares[from + 1] && !b->squares[from + 2] && !attacked(b, from + 1, !b->black)) add(b, moves, &n, from, from + 2, 0);
            if (rights & WhiteLong && !b->squares[from - 1] && !b->squares[from - 2] && !b->squares[from - 3] && !attacked(b, from - 1, !b->black)) add(b, moves, &n, from, from - 2, 0);
        }
    }
    return n;
}

static bool square_read(const char *text, int *square) {
    if (text[0] < 'a' || text[0] > 'h' || text[1] < '1' || text[1] > '8') return false;
    *square = at(text[0] - 'a', text[1] - '1');
    return true;
}
static char role_read(char c) {
    if (c >= 'a') c = (char)(c - 32);
    return c && strchr("QRBN", c) ? c : 0;
}
bool ld_board_play_uci(ld_board *b, const char *text, size_t size, ld_move *played) {
    int from, to;
    char promotion = 0;
    if ((size != 4 && size != 5) || !square_read(text, &from) || !square_read(text + 2, &to)) return false;
    if (size == 5 && !(promotion = role_read(text[4]))) return false;
    /* Castling may also be the king taking its own rook. */
    if (kind(b->squares[from]) == 'K' && b->squares[to] == piece_of('R', is_black(b->squares[from]))) to = to > from ? from + 2 : from - 2;
    ld_move moves[256];
    for (size_t i = ld_board_legal(b, moves); i--;) {
        if (moves[i].from != from || moves[i].to != to || moves[i].promotion != promotion) continue;
        *played = moves[i];
        ld_board_play(b, moves[i]);
        return true;
    }
    return false;
}
bool ld_board_play_san(ld_board *b, const char *text, size_t size, ld_move *played) {
    while (size && strchr("+#!?", text[size - 1])) --size;
    const ld_span word = {text, size};
    ld_move moves[256], found = {0, 0, 0};
    const size_t count = ld_board_legal(b, moves);
    int to, file = -1, rank = -1, fits = 0;
    char role = 'P', promotion = 0;
    if (ld_same(word, "O-O") || ld_same(word, "0-0") || ld_same(word, "O-O-O") || ld_same(word, "0-0-0")) {
        for (size_t i = 0; i < count; ++i) {
            if (kind(b->squares[moves[i].from]) == 'K' && moves[i].to - moves[i].from == (size == 3 ? 2 : -2)) { found = moves[i]; fits = 1; }
        }
    } else {
        if (size > 2 && !ld_is_digit(text[size - 1])) {
            if (!(promotion = role_read(text[size - 1]))) return false;
            size -= text[size - 2] == '=' ? 2 : 1;
        }
        size_t i = 0;
        if (size && strchr("NBRQK", text[0])) role = text[i++];
        if (size < i + 2 || !square_read(text + size - 2, &to)) return false;
        for (; i < size - 2; ++i) {
            const char c = text[i];
            if (c >= 'a' && c <= 'h') file = c - 'a';
            else if (c >= '1' && c <= '8') rank = c - '1';
            else if (c != 'x' && c != ':' && c != '-') return false;
        }
        for (i = 0; i < count; ++i) {
            const ld_move m = moves[i];
            if (m.to != to || m.promotion != promotion || kind(b->squares[m.from]) != role || (file >= 0 && m.from % 8 != file) || (rank >= 0 && m.from / 8 != rank)) continue;
            if (role == 'K' && abs(m.to - m.from) == 2) continue;
            found = m;
            ++fits;
        }
    }
    if (fits != 1) return false;        /* two moves for the same words is no answer */
    *played = found;
    ld_board_play(b, found);
    return true;
}
void ld_move_uci(ld_move m, char out[6]) {
    snprintf(out, 6, "%c%c%c%c", 'a' + m.from % 8, '1' + m.from / 8, 'a' + m.to % 8, '1' + m.to / 8);
    if (m.promotion) { out[4] = ld_lower(m.promotion); out[5] = 0; }
}
void ld_board_san(const ld_board *b, ld_move m, char out[12]) {
    const char piece = b->squares[m.from], role = kind(piece);
    size_t n = 0;
    ld_move moves[256];
    if (role == 'K' && abs(m.to - m.from) == 2) {
        n = (size_t)snprintf(out, 12, "%s", m.to > m.from ? "O-O" : "O-O-O");
    } else {
        const bool capture = b->squares[m.to] || (role == 'P' && m.to == b->en_passant);
        if (role == 'P') { if (capture) out[n++] = (char)('a' + m.from % 8); }
        else {
            bool others = false, same_file = false, same_rank = false;
            out[n++] = role;
            for (size_t i = ld_board_legal(b, moves); i--;) {
                if (moves[i].to != m.to || moves[i].from == m.from || b->squares[moves[i].from] != piece) continue;
                others = true;
                same_file |= moves[i].from % 8 == m.from % 8;
                same_rank |= moves[i].from / 8 == m.from / 8;
            }
            /* The file if that settles it, else the rank, else both. */
            if (others && (!same_file || same_rank)) out[n++] = (char)('a' + m.from % 8);
            if (others && same_file) out[n++] = (char)('1' + m.from / 8);
        }
        if (capture) out[n++] = 'x';
        out[n++] = (char)('a' + m.to % 8);
        out[n++] = (char)('1' + m.to / 8);
        if (m.promotion) { out[n++] = '='; out[n++] = m.promotion; }
    }
    ld_board after = *b;
    ld_board_play(&after, m);
    if (in_check(&after, after.black)) out[n++] = ld_board_legal(&after, moves) ? '+' : '#';
    out[n] = 0;
}
