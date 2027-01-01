/* The sieve, and what can be made of the files of the open database. */
#include "internal.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* No game and no line is nearly this long. What is, is not what it says it is. */
enum { Longest = 256 << 20 };
static const char Start[] = "\n[Event ";
enum { StartSize = sizeof Start - 1 };

struct ld_sieve { ld_filter filter; ld_text text; uint64_t limit, read, kept; };

ld_sieve *ld_sieve_create(const ld_filter *filter, uint64_t limit) {
    ld_sieve *s = calloc(1, sizeof *s);
    if (s && filter) s->filter = *filter;
    if (s) s->limit = limit;
    return s;
}
void ld_sieve_destroy(ld_sieve *s) {
    if (!s) return;
    ld_text_free(&s->text);
    free(s);
}
uint64_t ld_sieve_read(const ld_sieve *s) { return s->read; }
uint64_t ld_sieve_kept(const ld_sieve *s) { return s->kept; }

static ld_result sift(ld_sieve *s, size_t whole, ld_output *output, ld_error *error) {
    size_t at = 0;
    ld_game game;
    while ((!s->limit || s->read < s->limit) && ld_next_game(s->text.at, whole, &at, &game)) {
        ++s->read;
        if (!ld_filter_keeps(&s->filter, &game)) continue;
        ++s->kept;
        if (output && (ld_output_write(output, game.raw.at, game.raw.size, error) || ld_output_write(output, "\n\n", 2, error))) return LD_FAILED;
    }
    s->text.size -= whole;
    memmove(s->text.at, s->text.at + whole, s->text.size);
    return LD_OK;
}
ld_result ld_sieve_feed(ld_sieve *s, const void *data, size_t size, ld_output *output, ld_error *error) {
    if (!size) return LD_OK;
    /* The new piece may complete a start that the old text ends in the middle of. */
    const size_t from = s->text.size > StartSize - 1 ? s->text.size - (StartSize - 1) : 0;
    ld_text_add(&s->text, data, size);
    if (s->text.failed) return ld_fail(error, "There is not enough memory.");
    /* A game is whole once the next one has begun. */
    for (size_t at = s->text.size; at-- > from;) {
        if (s->text.at[at] == '\n' && s->text.size - at >= StartSize && !memcmp(s->text.at + at, Start, StartSize)) return sift(s, at + 1, output, error);
    }
    return s->text.size > Longest ? ld_fail(error, "This does not look like a file of games.") : LD_OK;
}
ld_result ld_sieve_finish(ld_sieve *s, bool whole, ld_output *output, ld_error *error) {
    if (!whole) s->text.size = 0;
    return s->text.size ? sift(s, s->text.size, output, error) : LD_OK;
}

static bool ends_with(const char *text, const char *end) {
    const size_t a = strlen(text), b = strlen(end);
    return a >= b && !_stricmp(text + a - b, end);
}
/* "x\a.pgn.zst" with ".pgn" and "_filtered.pgn" becomes "x\a_filtered.pgn". */
static ld_result target(const char *source, const char *end, const char *instead, bool fresh, char out[LD_PATH], ld_error *error) {
    size_t size = strlen(source);
    if (ends_with(source, ".zst")) size -= 4;
    const size_t cut = strlen(end);
    if (size < cut || _strnicmp(source + size - cut, end, cut)) return ld_fail(error, "%.200s is not a %s file.", ld_base_name(source), end);
    char wanted[LD_PATH];
    const int n = snprintf(wanted, sizeof wanted, "%.*s%s", (int)(size - cut), source, instead);
    if (size >= LD_PATH || n < 0 || n >= LD_PATH) return ld_fail(error, "The path is too long.");
    if (!fresh) { memcpy(out, wanted, sizeof wanted); return LD_OK; }
    return ld_free_name(wanted, out) ? LD_OK : ld_fail(error, "There is no name left for %.200s.", ld_base_name(wanted));
}

static bool go_on(ld_progress progress, void *context, const ld_stream *in, uint64_t count) {
    return !progress || progress(context, ld_stream_done(in), ld_stream_total(in), count);
}
/* Saves what was made, or removes it if there is nothing to show or something went wrong. */
static ld_result finish(ld_result result, ld_output *out, const char *path, ld_summary *summary, ld_error *error) {
    summary->output[0] = 0;
    if (result != LD_OK || !summary->kept) { ld_output_discard(out); return result; }
    summary->size = ld_output_size(out);
    result = ld_output_commit(out, error);
    if (result == LD_OK) snprintf(summary->output, sizeof summary->output, "%s", path);
    return result;
}

static ld_result sieve_file(const char *source, ld_output *out, const ld_filter *filter, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    ld_stream *in = ld_stream_open(source, error);
    ld_sieve *sieve = in ? ld_sieve_create(filter, 0) : NULL;
    ld_result result = sieve ? LD_OK : LD_FAILED;
    if (in && !sieve) ld_fail(error, "There is not enough memory.");
    while (result == LD_OK) {
        const char *data;
        size_t size;
        result = ld_stream_next(in, &data, &size, error);
        if (result) break;
        result = size ? ld_sieve_feed(sieve, data, size, out, error) : ld_sieve_finish(sieve, true, out, error);
        summary->read = ld_sieve_read(sieve);
        summary->kept = ld_sieve_kept(sieve);
        if (result == LD_OK && !go_on(progress, context, in, summary->kept)) result = LD_CANCELLED;
        if (!size) break;
    }
    ld_sieve_destroy(sieve);
    ld_stream_close(in);
    return result;
}
ld_result ld_count_file(const char *source, const ld_filter *filter, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    *summary = (ld_summary){0};
    return sieve_file(source, NULL, filter, progress, context, summary, error);
}
ld_result ld_filter_file(const char *source, const ld_filter *filter, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    char path[LD_PATH];
    *summary = (ld_summary){0};
    if (target(source, ".pgn", "_filtered.pgn", true, path, error)) return LD_FAILED;
    ld_output *out = ld_output_create(path, error);
    return out ? finish(sieve_file(source, out, filter, progress, context, summary, error), out, path, summary, error) : LD_FAILED;
}

/* As it is, counting games in PGN and lines in everything else. */
ld_result ld_unpack(const char *source, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    char path[LD_PATH];
    *summary = (ld_summary){0};
    if (!ends_with(source, ".zst")) return ld_fail(error, "%.200s is not packed.", ld_base_name(source));
    if (target(source, "", "", false, path, error)) return LD_FAILED;
    const bool games = ends_with(path, ".pgn"), names = ends_with(path, ".csv");
    ld_stream *in = ld_stream_open(source, error);
    ld_output *out = in ? ld_output_create(path, error) : NULL;
    ld_result result = out ? LD_OK : LD_FAILED;
    char tail[2 * StartSize] = "\n";         /* the end of the last block and the start of this one */
    size_t kept = 1;
    char last = '\n';
    while (result == LD_OK) {
        const char *data;
        size_t size;
        result = ld_stream_next(in, &data, &size, error);
        if (result || !size) break;
        result = ld_output_write(out, data, size, error);
        if (games) {
            const size_t more = size < StartSize - 1 ? size : StartSize - 1;
            memcpy(tail + kept, data, more);
            for (size_t i = 0; i < kept; ++i) if (kept + more - i >= StartSize && !memcmp(tail + i, Start, StartSize)) ++summary->read;
            for (size_t at = 0; at < size; ++at) {
                at += ld_find_pair(data + at, size - at, '\n', '[');
                if (at < size && size - at >= StartSize && !memcmp(data + at, Start, StartSize)) ++summary->read;
            }
            if (size >= StartSize - 1) { kept = StartSize - 1; memcpy(tail, data + size - kept, kept); }
            else {
                const size_t all = kept + more, keep = all < StartSize - 1 ? all : StartSize - 1;
                memmove(tail, tail + all - keep, keep);
                kept = keep;
            }
        } else for (size_t at = 0; at < size; ++at) {
            at += ld_find_byte(data + at, size - at, '\n');
            if (at < size) ++summary->read;
        }
        last = data[size - 1];
        if (result == LD_OK && !go_on(progress, context, in, summary->read)) result = LD_CANCELLED;
    }
    if (!games && last != '\n') ++summary->read;
    if (names && summary->read) --summary->read;
    ld_stream_close(in);
    const uint64_t count = summary->read;
    summary->kept = 1;                      /* even an empty file is what was asked for */
    result = finish(result, out, path, summary, error);
    summary->kept = count;
    return result;
}

/* ---- Tables, a line at a time. `shape` writes what is made of a line and says whether anything was. */
typedef bool (*shape_line)(void *options, ld_span line, ld_text *out, uint64_t *unreadable);
typedef struct frame { const char *begin, *between, *end; bool names, keep_names; } frame;

static ld_result run(const char *source, const char *path, const frame *frame, shape_line shape, void *options, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    ld_stream *in = ld_stream_open(source, error);
    ld_output *out = in ? ld_output_create(path, error) : NULL;
    ld_result result = out ? ld_output_write(out, frame->begin, strlen(frame->begin), error) : LD_FAILED;
    ld_text text = {0}, record = {0};
    bool first = frame->names;
    while (result == LD_OK) {
        const char *data;
        size_t size;
        result = ld_stream_next(in, &data, &size, error);
        if (result) break;
        const size_t old = text.size;
        ld_text_add(&text, data, size);
        if (!size && text.size && text.at[text.size - 1] != '\n') ld_text_add(&text, "\n", 1);
        size_t from = 0, look = size ? old : 0;
        while (look < text.size) {
            const size_t end = look + ld_find_byte(text.at + look, text.size - look, '\n');
            if (end >= text.size) break;
            ld_span line = {text.at + from, end - from};
            from = look = end + 1;
            if (line.size && line.at[line.size - 1] == '\r') --line.size;
            if (!line.size) continue;
            record.size = 0;
            if (first) {
                first = false;
                if (!frame->keep_names) continue;
                ld_text_add(&record, line.at, line.size);
                ld_text_add(&record, "\n", 1);
            } else {
                ++summary->read;
                if (summary->kept) ld_text_puts(&record, frame->between);
                if (!shape(options, line, &record, &summary->unreadable)) continue;
                ++summary->kept;
            }
            result = record.failed ? ld_fail(error, "There is not enough memory.") : ld_output_write(out, record.at, record.size, error);
            if (result) break;
        }
        if (result) break;
        text.size -= from;
        if (text.size) memmove(text.at, text.at + from, text.size);
        if (text.failed) result = ld_fail(error, "There is not enough memory.");
        else if (text.size > Longest) result = ld_fail(error, "%.200s is not a table of lines.", ld_base_name(source));
        else if (!go_on(progress, context, in, summary->kept)) result = LD_CANCELLED;
        if (!size) break;
    }
    if (result == LD_OK) result = ld_output_write(out, frame->end, strlen(frame->end), error);
    ld_text_free(&text);
    ld_text_free(&record);
    ld_stream_close(in);
    return finish(result, out, path, summary, error);
}

static bool whole_number(ld_span s, int64_t *value) {
    size_t i = s.size && s.at[0] == '-';
    int64_t v = 0;
    if (i == s.size) return false;
    for (const size_t from = i; i < s.size; ++i) {
        if (!ld_is_digit(s.at[i]) || i - from > 17) return false;
        v = v * 10 + (s.at[i] - '0');
    }
    *value = s.at[0] == '-' ? -v : v;
    return true;
}

/* ---- Puzzles: PuzzleId,FEN,Moves,Rating,RatingDeviation,Popularity,NbPlays,Themes,GameUrl,OpeningTags,DailyDate */
enum { Id, Fen, Moves, Rating, Deviation, Popularity, Plays, Themes, GameUrl, Openings, Daily, Columns };
typedef struct puzzles { ld_puzzle_options ask; char opening[128]; } puzzles;

static bool separator(char c) { return c == ' ' || c == ',' || c == ';'; }
static bool any_theme(const char *wanted, ld_span themes, bool *asked) {
    bool found = false;
    *asked = false;
    while (wanted && *wanted) {
        while (separator(*wanted)) ++wanted;
        const char *from = wanted;
        while (*wanted && !separator(*wanted)) ++wanted;
        const size_t size = (size_t)(wanted - from);
        if (!size) break;
        *asked = true;
        for (size_t i = 0; i < themes.size && !found;) {
            size_t end = i;
            while (end < themes.size && themes.at[end] != ' ') ++end;
            found = end - i == size && !_strnicmp(themes.at + i, from, size);
            i = end + 1;
        }
    }
    return found;
}
static bool contains(ld_span text, const char *word) {
    const size_t n = strlen(word);
    for (size_t i = 0; i + n <= text.size; ++i) if (!_strnicmp(text.at + i, word, n)) return true;
    return !n;
}
static void tag(ld_text *out, const char *name, ld_span value) {
    if (!value.size) return;
    ld_text_format(out, "[%s \"", name);
    for (size_t i = 0; i < value.size; ++i) {
        if (value.at[i] == '"' || value.at[i] == '\\') ld_text_add(out, "\\", 1);
        ld_text_add(out, value.at + i, 1);
    }
    ld_text_puts(out, "\"]\n");
}
/* The table gives the position before the opponent's move; the solver sees the one after it. */
static bool puzzle_game(const ld_span c[Columns], bool with_first, ld_text *out) {
    ld_board board;
    if (!ld_board_read(&board, c[Fen].at, c[Fen].size)) return false;
    char fen[100], san[12];
    ld_text line = {0};
    int count = 0;
    if (with_first) ld_board_fen(&board, fen);
    for (size_t i = 0; i < c[Moves].size;) {
        size_t end = i;
        while (end < c[Moves].size && c[Moves].at[end] != ' ') ++end;
        ld_board after = board;
        ld_move move;
        if (!ld_board_play_uci(&after, c[Moves].at + i, end - i, &move)) { ld_text_free(&line); return false; }
        if (count || with_first) {
            if (line.size) ld_text_add(&line, " ", 1);
            if (!board.black) ld_text_format(&line, "%u. ", board.fullmoves);
            else if (!line.size) ld_text_format(&line, "%u... ", board.fullmoves);
            ld_board_san(&board, move, san);
            ld_text_puts(&line, san);
        } else ld_board_fen(&after, fen);
        board = after;
        ++count;
        i = end + 1;
    }
    if (count < 2) { ld_text_free(&line); return false; }
    const int id = (int)(c[Id].size < 20 ? c[Id].size : 20);
    ld_text_format(out, "[Event \"Lichess puzzle %.*s\"]\n[Site \"https://lichess.org/training/%.*s\"]\n", id, c[Id].at, id, c[Id].at);
    ld_text_puts(out, "[Date \"????.??.??\"]\n[Round \"-\"]\n[White \"?\"]\n[Black \"?\"]\n[Result \"*\"]\n[SetUp \"1\"]\n");
    tag(out, "FEN", (ld_span){fen, strlen(fen)});
    tag(out, "PuzzleId", c[Id]);
    tag(out, "PuzzleRating", c[Rating]);
    tag(out, "PuzzleRatingDeviation", c[Deviation]);
    tag(out, "PuzzlePopularity", c[Popularity]);
    tag(out, "PuzzlePlays", c[Plays]);
    tag(out, "Themes", c[Themes]);
    /* From the family down to the variation; the last says most. */
    size_t from = c[Openings].size;
    while (from && c[Openings].at[from - 1] != ' ') --from;
    if (from < c[Openings].size) {
        ld_text_puts(out, "[Opening \"");
        for (; from < c[Openings].size; ++from) ld_text_add(out, c[Openings].at[from] == '_' ? " " : c[Openings].at + from, 1);
        ld_text_puts(out, "\"]\n");
    }
    tag(out, "GameUrl", c[GameUrl]);
    ld_text_add(out, "\n", 1);
    ld_text_add(out, line.at, line.size);
    ld_text_puts(out, " *\n\n");
    if (line.failed) out->failed = true;
    ld_text_free(&line);
    return true;
}
static void words(ld_text *out, const char *name, ld_span text) {
    ld_text_format(out, ",\"%s\":[", name);
    bool some = false;
    for (size_t i = 0; i < text.size;) {
        size_t end = i;
        while (end < text.size && text.at[end] != ' ') ++end;
        if (end > i) {
            if (some) ld_text_add(out, ",", 1);
            ld_text_json(out, text.at + i, end - i);
            some = true;
        }
        i = end + 1;
    }
    ld_text_add(out, "]", 1);
}
static bool puzzle(void *context, ld_span line, ld_text *out, uint64_t *unreadable) {
    const puzzles *p = context;
    const ld_puzzle_options *o = &p->ask;
    ld_span c[Columns];
    size_t at = 0;
    int n = 0;
    for (; n < Columns && at <= line.size; ++n) {
        const size_t size = ld_find_byte(line.at + at, line.size - at, ',');
        c[n] = (ld_span){line.at + at, size};
        at += size + 1;
    }
    int64_t rating, deviation, popularity, plays;
    /* The last columns have not always been there. */
    if (n <= Themes || !whole_number(c[Rating], &rating) || !whole_number(c[Deviation], &deviation) ||
        !whole_number(c[Popularity], &popularity) || !whole_number(c[Plays], &plays)) { ++*unreadable; return false; }
    for (; n < Columns; ++n) c[n] = (ld_span){"", 0};
    bool asked;
    if ((o->min_rating && rating < o->min_rating) || (o->max_rating && rating > o->max_rating) || (o->max_deviation && deviation > o->max_deviation) ||
        (o->min_popularity > -100 && popularity < o->min_popularity) || (o->min_plays && plays < o->min_plays)) return false;
    if (!any_theme(o->themes_any, c[Themes], &asked) && asked) return false;
    if (any_theme(o->themes_none, c[Themes], &asked) || !contains(c[Openings], p->opening)) return false;
    if (o->format == LD_CSV) { ld_text_add(out, line.at, line.size); ld_text_add(out, "\n", 1); return true; }
    if (o->format == LD_PGN) {
        const size_t before = out->size;
        if (puzzle_game(c, o->with_first_move, out)) return true;
        out->size = before;
        ++*unreadable;
        return false;
    }
    ld_text_puts(out, "{\"PuzzleId\":");
    ld_text_json(out, c[Id].at, c[Id].size);
    ld_text_puts(out, ",\"FEN\":");
    ld_text_json(out, c[Fen].at, c[Fen].size);
    words(out, "Moves", c[Moves]);
    ld_text_format(out, ",\"Rating\":%lld,\"RatingDeviation\":%lld,\"Popularity\":%lld,\"NbPlays\":%lld", rating, deviation, popularity, plays);
    words(out, "Themes", c[Themes]);
    ld_text_puts(out, ",\"GameUrl\":");
    ld_text_json(out, c[GameUrl].at, c[GameUrl].size);
    words(out, "OpeningTags", c[Openings]);
    int64_t date;
    if (whole_number(c[Daily], &date)) ld_text_format(out, ",\"DailyDate\":%lld", date);
    ld_text_add(out, "}", 1);
    return true;
}
static bool puzzles_filtered(const ld_puzzle_options *o) {
    bool any, none;
    const ld_span nothing = {"", 0};
    any_theme(o->themes_any, nothing, &any);
    any_theme(o->themes_none, nothing, &none);
    return o->min_rating || o->max_rating || o->max_deviation || o->min_plays || o->min_popularity > -100 || any || none || (o->opening && *o->opening);
}
bool ld_puzzles_plain(const ld_puzzle_options *o) { return o->format == LD_CSV && !puzzles_filtered(o); }

ld_result ld_puzzles(const char *source, const ld_puzzle_options *options, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    static const char *const ends[2][3] = {{".csv", ".json", ".pgn"}, {"_filtered.csv", "_filtered.json", "_filtered.pgn"}};
    char path[LD_PATH];
    puzzles p = {*options, ""};
    *summary = (ld_summary){0};
    if ((unsigned)options->format > LD_PGN) return ld_fail(error, "That is not a format for puzzles.");
    /* Opening names are written with underscores for spaces. */
    if (options->opening) snprintf(p.opening, sizeof p.opening, "%s", options->opening);
    for (char *c = p.opening; *c; ++c) if (*c == ' ') *c = '_';
    if (target(source, ".csv", ends[puzzles_filtered(options)][options->format], true, path, error)) return LD_FAILED;
    const frame f = options->format == LD_JSON ? (frame){"[\n", ",\n", "\n]\n", true, false} : (frame){"", "", "", true, options->format == LD_CSV};
    return run(source, path, &f, puzzle, &p, progress, context, summary, error);
}

/* ---- Evaluations: {"fen":"…","evals":[{"pvs":[{"cp":1,"line":"…"}],"knodes":1,"depth":1}]} on each line */
typedef struct json { const char *at, *end; } json;
typedef struct analysis { int64_t depth, knodes, cp, mate; bool has_cp, has_mate; ld_span line; } analysis;

static bool sign(json *j, char c) {
    while (j->at < j->end && ld_is_space(*j->at)) ++j->at;
    if (j->at >= j->end || *j->at != c) return false;
    ++j->at;
    return true;
}
/* No escapes: what matters here never has any. */
static bool string(json *j, ld_span *s) {
    if (!sign(j, '"')) return false;
    const size_t size = ld_find_byte(j->at, (size_t)(j->end - j->at), '"');
    if (j->at + size >= j->end || memchr(j->at, '\\', size)) return false;
    *s = (ld_span){j->at, size};
    j->at += size + 1;
    return true;
}
static bool json_number(json *j, int64_t *value) {
    while (j->at < j->end && ld_is_space(*j->at)) ++j->at;
    const char *from = j->at;
    while (j->at < j->end && (ld_is_digit(*j->at) || *j->at == '-')) ++j->at;
    return whole_number((ld_span){from, (size_t)(j->at - from)}, value);
}
static bool skip_value(json *j) {
    ld_span s;
    int depth = 0;
    do {
        while (j->at < j->end && ld_is_space(*j->at)) ++j->at;
        if (j->at >= j->end) return false;
        const char c = *j->at;
        if (c == '"') { if (!string(j, &s)) return false; }
        else if (c == '{' || c == '[') { ++depth; ++j->at; }
        else if (c == '}' || c == ']') { if (!depth--) return false; ++j->at; }
        else if (depth && (c == ',' || c == ':')) ++j->at;
        else {
            const char *from = j->at;
            while (j->at < j->end && (ld_is_letter(*j->at) || ld_is_digit(*j->at) || *j->at == '-' || *j->at == '+' || *j->at == '.')) ++j->at;
            if (j->at == from) return false;
        }
    } while (depth);
    return true;
}
/* Reads one analysis. Of its lines the first is the best. */
static bool read_analysis(json *j, analysis *a, bool *usable) {
    ld_span key;
    *a = (analysis){0};
    *usable = false;
    if (!sign(j, '{')) return false;
    if (sign(j, '}')) return true;
    do {
        if (!string(j, &key) || !sign(j, ':')) return false;
        if (ld_same(key, "depth")) { if (!json_number(j, &a->depth)) return false; }
        else if (ld_same(key, "knodes")) { if (!json_number(j, &a->knodes)) return false; }
        else if (ld_same(key, "pvs")) {
            if (!sign(j, '[')) return false;
            if (sign(j, ']')) continue;
            bool first = true;
            do {
                if (!first) { if (!skip_value(j)) return false; continue; }
                first = false;
                if (!sign(j, '{')) return false;
                do {
                    if (!string(j, &key) || !sign(j, ':')) return false;
                    if (ld_same(key, "cp")) a->has_cp = json_number(j, &a->cp);
                    else if (ld_same(key, "mate")) a->has_mate = json_number(j, &a->mate);
                    else if (ld_same(key, "line")) *usable = string(j, &a->line);
                    else if (!skip_value(j)) return false;
                } while (sign(j, ','));
                if (!sign(j, '}')) return false;
            } while (sign(j, ','));
            if (!sign(j, ']')) return false;
        } else if (!skip_value(j)) return false;
    } while (sign(j, ','));
    return sign(j, '}');
}
static bool evaluation(void *context, ld_span line, ld_text *out, uint64_t *unreadable) {
    const ld_eval_options *o = context;
    json j = {line.at, line.at + line.size};
    ld_span key, fen;
    const size_t before = out->size;
    /* Lichess writes the position first, and nothing else would be of use without it. */
    if (!sign(&j, '{') || !string(&j, &key) || !ld_same(key, "fen") || !sign(&j, ':') || !string(&j, &fen) || !sign(&j, ',') ||
        !string(&j, &key) || !ld_same(key, "evals") || !sign(&j, ':') || !sign(&j, '[')) goto bad;
    if (o->max_pieces) {
        uint32_t pieces = 0;
        for (size_t i = 0; i < fen.size && fen.at[i] != ' '; ++i) pieces += ld_is_letter(fen.at[i]);
        if (pieces > o->max_pieces) return false;
    }
    analysis best = {0};
    size_t some = 0;
    if (!sign(&j, ']')) {
        do {
            analysis a;
            bool usable;
            while (j.at < j.end && ld_is_space(*j.at)) ++j.at;
            const char *from = j.at;
            if (!read_analysis(&j, &a, &usable)) goto bad;
            if (!usable || a.depth < (int64_t)o->min_depth) continue;
            /* Of two equally deep the first, which has fewer lines. */
            if (!some || a.depth > best.depth) best = a;
            if (o->format == LD_EVAL_ALL) {
                if (!some) { ld_text_puts(out, "{\"fen\":"); ld_text_json(out, fen.at, fen.size); ld_text_puts(out, ",\"evals\":["); }
                else ld_text_add(out, ",", 1);
                ld_text_add(out, from, (size_t)(j.at - from));
            }
            ++some;
        } while (sign(&j, ','));
        if (!sign(&j, ']')) goto bad;
    }
    if (!some) return false;
    if (o->format == LD_EVAL_ALL) { ld_text_puts(out, "]}\n"); return true; }
    if (o->format == LD_EVAL_CSV) {
        ld_text_add(out, fen.at, fen.size);
        ld_text_format(out, ",%lld,%lld,", best.depth, best.knodes);
        if (best.has_cp) ld_text_format(out, "%lld", best.cp);
        ld_text_add(out, ",", 1);
        if (best.has_mate) ld_text_format(out, "%lld", best.mate);
        ld_text_add(out, ",", 1);
        ld_text_add(out, best.line.at, ld_find_byte(best.line.at, best.line.size, ' '));
        ld_text_add(out, ",", 1);
        ld_text_add(out, best.line.at, best.line.size);
        ld_text_add(out, "\n", 1);
        return true;
    }
    ld_text_puts(out, "{\"fen\":");
    ld_text_json(out, fen.at, fen.size);
    ld_text_format(out, ",\"depth\":%lld,\"knodes\":%lld", best.depth, best.knodes);
    if (best.has_cp) ld_text_format(out, ",\"cp\":%lld", best.cp);
    if (best.has_mate) ld_text_format(out, ",\"mate\":%lld", best.mate);
    ld_text_puts(out, ",\"line\":");
    ld_text_json(out, best.line.at, best.line.size);
    ld_text_puts(out, "}\n");
    return true;
bad:
    out->size = before;
    ++*unreadable;
    return false;
}
bool ld_evaluations_plain(const ld_eval_options *o) { return o->format == LD_EVAL_ALL && !o->min_depth && !o->max_pieces; }

ld_result ld_evaluations(const char *source, const ld_eval_options *options, ld_progress progress, void *context, ld_summary *summary, ld_error *error) {
    static const char *const ends[] = {"_filtered.jsonl", "_best.jsonl", ".csv"};
    char path[LD_PATH];
    ld_eval_options o = *options;
    *summary = (ld_summary){0};
    if ((unsigned)o.format > LD_EVAL_CSV) return ld_fail(error, "That is not a format for evaluations.");
    if (target(source, ".jsonl", ends[o.format], true, path, error)) return LD_FAILED;
    const frame f = {o.format == LD_EVAL_CSV ? "fen,depth,knodes,cp,mate,best_move,line\n" : "", "", "", false, false};
    return run(source, path, &f, evaluation, &o, progress, context, summary, error);
}
