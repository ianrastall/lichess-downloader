/* Splitting PGN into games, reading tags and the main line, and deciding which games to keep. */
#include "internal.h"
#include <string.h>

static const char Event[] = "[Event ";

bool ld_same(ld_span a, const char *b) {
    size_t i = 0;
    for (; i < a.size; ++i) if (!b[i] || ld_lower(a.at[i]) != ld_lower(b[i])) return false;
    return !b[i];
}

/* Where the next game starts after `from`: at a line that begins with an Event tag. */
static size_t next_start(const char *text, size_t size, size_t from) {
    while (from < size) {
        const size_t at = from + ld_find_pair(text + from, size - from, '\n', '[');
        if (at >= size) return size;
        if (size - at > sizeof Event - 1 && !memcmp(text + at + 1, Event, sizeof Event - 1)) return at + 1;
        from = at + 1;
    }
    return size;
}

bool ld_next_game(const char *text, size_t size, size_t *from, ld_game *game) {
    size_t start = *from;
    while (start < size && ld_is_space(text[start])) ++start;
    if (start >= size) { *from = size; return false; }
    /* The tags: lines that begin with a bracket. */
    size_t at = start;
    while (at < size) {
        if (ld_is_space(text[at])) { ++at; continue; }
        if (text[at] != '[') break;
        const size_t line = at;
        at += ld_find_byte(text + at, size - at, '\n');
        /* A game without moves ends where the next one begins. */
        if (line > start && size - line >= sizeof Event - 1 && !memcmp(text + line, Event, sizeof Event - 1)) { at = line; break; }
    }
    const size_t moves = at < size ? at : size;
    const bool empty = moves < size && text[moves] == '[';
    const size_t next = empty ? moves : next_start(text, size, moves ? moves - 1 : 0);
    size_t end = next;
    while (end > start && ld_is_space(text[end - 1])) --end;
    game->raw = (ld_span){text + start, end - start};
    game->tags = (ld_span){text + start, (moves < end ? moves : end) - start};
    game->moves = (ld_span){text + (moves < end ? moves : end), moves < end ? end - moves : 0};
    *from = next;
    return true;
}

/* Reads the tag on the line at *at and moves to the next line. */
static bool read_tag(ld_span tags, size_t *at, ld_span *name, ld_span *value) {
    while (*at < tags.size) {
        const char *line = tags.at + *at;
        size_t size = ld_find_byte(line, tags.size - *at, '\n');
        *at += size + 1;
        while (size && ld_is_space(line[size - 1])) --size;
        size_t i = 1;
        if (size < 2 || line[0] != '[') continue;
        while (i < size && !ld_is_space(line[i]) && line[i] != '"') ++i;
        *name = (ld_span){line + 1, i - 1};
        while (i < size && ld_is_space(line[i])) ++i;
        size_t end = size;
        if (end > i && line[end - 1] == ']') --end;
        while (end > i && ld_is_space(line[end - 1])) --end;
        if (i < end && line[i] == '"') ++i;
        if (end > i && line[end - 1] == '"') --end;
        *value = (ld_span){line + i, end - i};
        return true;
    }
    return false;
}

bool ld_tag(const ld_game *game, const char *name, ld_span *value) {
    size_t at = 0;
    ld_span found;
    while (read_tag(game->tags, &at, &found, value)) if (ld_same(found, name)) return true;
    return false;
}

static bool token_ends(char c) { return ld_is_space(c) || c == '{' || c == '}' || c == '(' || c == ')' || c == ';'; }

ld_moves ld_walk_moves(ld_span moves) {
    const char *p = moves.at;
    const size_t n = moves.size;
    ld_moves found = {0, false};
    size_t i = 0, depth = 0;
    while (i < n) {
        const char c = p[i];
        if (ld_is_space(c) || c == '}') { ++i; continue; }
        if (c == '{') { i += 1 + ld_find_byte(p + i + 1, n - i - 1, '}') + 1; continue; }
        if (c == ';' || (c == '%' && (!i || p[i - 1] == '\n'))) { i += ld_find_byte(p + i, n - i, '\n'); continue; }
        if (c == '(') { ++depth; ++i; continue; }
        if (c == ')') { if (depth) --depth; ++i; continue; }
        size_t from = i;
        while (i < n && !token_ends(p[i])) ++i;
        if (depth) continue;
        const ld_span token = {p + from, i - from};
        if (c == '*' || ld_same(token, "1-0") || ld_same(token, "0-1") || ld_same(token, "1/2-1/2")) break;
        if (c == '$' || c == '!' || c == '?') continue;
        /* "12.", "12..." and "12.Nf3" */
        size_t digits = from;
        while (digits < i && ld_is_digit(p[digits])) ++digits;
        if (digits == i || p[digits] == '.') {
            from = digits;
            while (from < i && p[from] == '.') ++from;
        }
        if (from == i) continue;
        size_t end = i;
        while (end > from && (p[end - 1] == '!' || p[end - 1] == '?')) --end;
        if (end == from) continue;
        ++found.plies;
        found.mate = p[end - 1] == '#';
    }
    return found;
}

static uint32_t number(ld_span text) {
    uint32_t value = 0;
    for (size_t i = 0; i < text.size && ld_is_digit(text.at[i]); ++i) value = value > 100000 ? value : value * 10 + (uint32_t)(text.at[i] - '0');
    return value;
}

static unsigned speed_called(ld_span word) {
    static const struct { const char *name; unsigned speed; } names[] = {
        {"ultrabullet", LD_ULTRABULLET}, {"bullet", LD_BULLET}, {"blitz", LD_BLITZ}, {"rapid", LD_RAPID},
        {"classical", LD_CLASSICAL}, {"correspondence", LD_CORRESPONDENCE}};
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i) if (ld_same(word, names[i].name)) return names[i].speed;
    return 0;
}

static ld_span word_at(ld_span text, size_t *at) {
    while (*at < text.size && text.at[*at] == ' ') ++*at;
    const size_t from = *at;
    while (*at < text.size && text.at[*at] != ' ') ++*at;
    return (ld_span){text.at + from, *at - from};
}

/* "Rated Blitz game", and since 2026 "rated blitz game": what Lichess called it at the time. */
static unsigned speed_in_event(ld_span event) {
    size_t at = 0;
    const ld_span first = word_at(event, &at);
    return ld_same(first, "rated") || ld_same(first, "casual") ? speed_called(word_at(event, &at)) : 0;
}

/* By how long 40 moves would last, as Lichess reckons: "300+3" is blitz. */
static unsigned speed_of_clock(ld_span control) {
    if (ld_same(control, "-")) return LD_CORRESPONDENCE;
    size_t plus = 0;
    while (plus < control.size && ld_is_digit(control.at[plus])) ++plus;
    if (!plus || plus + 1 >= control.size || control.at[plus] != '+') return 0;
    for (size_t i = plus + 1; i < control.size; ++i) if (!ld_is_digit(control.at[i])) return 0;
    const uint64_t seconds = number((ld_span){control.at, plus}) + 40ull * number((ld_span){control.at + plus + 1, control.size - plus - 1});
    return seconds < 30 ? LD_ULTRABULLET : seconds < 180 ? LD_BULLET : seconds < 480 ? LD_BLITZ : seconds < 1500 ? LD_RAPID : LD_CLASSICAL;
}

/* A tournament may be called anything, so the clock counts for more than a word in its name. */
static unsigned speed_of(ld_span event, ld_span control) {
    unsigned speed = speed_in_event(event);
    if (!speed) speed = speed_of_clock(control);
    for (size_t at = 0; !speed && at < event.size;) speed = speed_called(word_at(event, &at));
    return speed;
}

unsigned ld_speed(const ld_game *game) {
    ld_span event = {"", 0}, control = {"", 0};
    if (!ld_tag(game, "Event", &event)) event.size = 0;
    if (!ld_tag(game, "TimeControl", &control)) control.size = 0;
    return speed_of(event, control);
}

bool ld_filter_is_empty(const ld_filter *f) {
    return !f || !(f->min_elo || f->max_elo || f->min_average || f->max_average || f->min_moves || f->max_moves || f->without_speeds ||
                   f->standard_only || f->mate_only || f->no_bots || f->evaluated_only || f->played_out_only);
}

/* The tags settle most games, so that few need their moves read. */
bool ld_filter_keeps(const ld_filter *f, const ld_game *game) {
    if (ld_filter_is_empty(f)) return true;
    uint32_t white = 0, black = 0;
    ld_span name, value, event = {"", 0}, control = {"", 0};
    for (size_t at = 0; read_tag(game->tags, &at, &name, &value);) {
        /* The length tells most of them apart. */
        switch (name.size) {
        case 3: if (f->standard_only && value.size && ld_same(name, "FEN")) return false; break;
        case 5: if (ld_same(name, "Event")) event = value; break;
        case 6: if (f->played_out_only && ld_same(name, "Result") && ld_same(value, "*")) return false; break;
        case 7: if (f->standard_only && ld_same(name, "Variant") && !ld_same(value, "Standard")) return false; break;
        case 8:
            if (ld_same(name, "WhiteElo")) white = number(value);
            else if (ld_same(name, "BlackElo")) black = number(value);
            break;
        case 10: if (f->no_bots && (ld_same(name, "WhiteTitle") || ld_same(name, "BlackTitle")) && ld_same(value, "BOT")) return false; break;
        case 11:
            if (ld_same(name, "TimeControl")) control = value;
            else if (f->played_out_only && ld_same(name, "Termination") && !ld_same(value, "Normal") && !ld_same(value, "Time forfeit")) return false;
            break;
        }
    }
    if (f->min_elo || f->max_elo || f->min_average || f->max_average) {
        const uint32_t low = white < black ? white : black, high = white < black ? black : white, average = (white + black) / 2;
        if (!low || low < f->min_elo || average < f->min_average || (f->max_elo && high > f->max_elo) || (f->max_average && average > f->max_average)) return false;
    }
    /* A game whose speed cannot be told is kept. */
    if (f->without_speeds && (speed_of(event, control) & f->without_speeds)) return false;
    if (f->evaluated_only) {
        bool found = false;
        for (size_t at = 0; !found && at < game->moves.size; ++at) {
            at += ld_find_pair(game->moves.at + at, game->moves.size - at, '[', '%');
            found = game->moves.size - (at < game->moves.size ? at : game->moves.size) >= 6 && !memcmp(game->moves.at + at, "[%eval", 6);
        }
        if (!found) return false;
    }
    if (!f->min_moves && !f->max_moves && !f->mate_only) return true;
    const ld_moves line = ld_walk_moves(game->moves);
    const uint32_t moves = line.plies / 2 + line.plies % 2;
    return moves >= f->min_moves && (!f->max_moves || moves <= f->max_moves) && (!f->mate_only || line.mate);
}
