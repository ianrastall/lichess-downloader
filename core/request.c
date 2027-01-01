/* Turning what somebody typed into a request to the Lichess API. */
#include "internal.h"
#include <stdio.h>
#include <string.h>

typedef struct parts { ld_span at[12]; int count; bool address; } parts;

/* The parts of a path: of an address on lichess.org, or of IDs with slashes between. */
static parts split(ld_span text) {
    parts p = {0};
    while (text.size && ld_is_space(*text.at)) { ++text.at; --text.size; }
    while (text.size && ld_is_space(text.at[text.size - 1])) --text.size;
    static const char *const starts[] = {"https://", "http://", "www."};
    ld_span rest = text;
    for (int i = 0; i < 3; ++i) {
        const size_t n = strlen(starts[i]);
        if (rest.size > n && !_strnicmp(rest.at, starts[i], n)) { rest.at += n; rest.size -= n; }
    }
    static const char host[] = "lichess.org/";
    if (rest.size >= sizeof host - 1 && !_strnicmp(rest.at, host, sizeof host - 1)) {
        p.address = true;
        text = (ld_span){rest.at + sizeof host - 1, rest.size - (sizeof host - 1)};
    }
    for (size_t i = 0; i < text.size;) {
        size_t end = i;
        while (end < text.size && text.at[end] != '/' && text.at[end] != '?' && text.at[end] != '#') ++end;
        if (end > i && p.count < 12) p.at[p.count++] = (ld_span){text.at + i, end - i};
        if (end < text.size && text.at[end] != '/') break;
        i = end + 1;
    }
    return p;
}
/* What follows a word in the address, or all when it is no address. */
static parts after(const char *text, const char *word) {
    parts p = split((ld_span){text, strlen(text)});
    if (!p.address) return p;
    for (int i = 0; i < p.count; ++i) {
        if (!ld_same(p.at[i], word)) continue;
        memmove(p.at, p.at + i + 1, (size_t)(p.count - i - 1) * sizeof *p.at);
        p.count -= i + 1;
        return p;
    }
    p.count = 0;
    return p;
}
static bool plain(ld_span s, const char *also) {
    for (size_t i = 0; i < s.size; ++i) if (!ld_is_letter(s.at[i]) && !ld_is_digit(s.at[i]) && (!s.at[i] || !strchr(also, s.at[i]))) return false;
    return s.size > 0;
}
static ld_result short_id(const parts *p, int which, const char *what, char id[9], ld_error *error) {
    if (which >= p->count || which < 0) return ld_fail(error, "Enter the ID of the %s, or the address of its page on Lichess.", what);
    const ld_span s = p->at[which];
    if (s.size != 8 || !plain(s, "")) return ld_fail(error, "%.*s is not the ID of a %s, which is eight letters and digits.", (int)(s.size < 60 ? s.size : 60), s.at, what);
    memcpy(id, s.at, 8);
    id[8] = 0;
    return LD_OK;
}
static ld_result user(const char *text, char name[32], ld_error *error) {
    const parts p = split((ld_span){text, strlen(text)});
    ld_span s = {"", 0};
    if (p.address) { if (p.count > 1 && ld_same(p.at[0], "@")) s = p.at[1]; }
    else if (p.count == 1) {
        s = p.at[0];
        if (*s.at == '@') { ++s.at; --s.size; }
    } else if (!p.count) return ld_fail(error, "Enter the name of a player.");
    if (s.size < 2 || s.size > 30 || !plain(s, "_-")) return ld_fail(error, "%.60s is not the name of a Lichess player.", text);
    memcpy(name, s.at, s.size);
    name[s.size] = 0;
    return LD_OK;
}

/* Any text with IDs or addresses of games in it. */
static ld_result game_ids(const char *text, ld_request *r, ld_error *error) {
    ld_text ids = {0};
    while (*text) {
        text += strspn(text, " ,;\t\r\n");
        const size_t n = strcspn(text, " ,;\t\r\n");
        if (!n) break;
        const parts p = split((ld_span){text, n});
        ld_span id = p.count ? p.at[0] : (ld_span){"", 0};
        /* The API itself writes lichess.org/game/ID. */
        if (p.address && p.count > 1 && ld_same(id, "game")) id = p.at[1];
        /* Seen from one side, a game has four more characters, for the player. */
        if (id.size == 12) id.size = 8;
        if (id.size != 8 || !plain(id, "")) {
            ld_text_free(&ids);
            return ld_fail(error, "%.*s is not the ID or the address of a game.", (int)(n < 80 ? n : 80), text);
        }
        bool known = false;
        for (size_t i = 0; i + 8 < ids.size && !known; i += 9) known = !memcmp(ids.at + i, id.at, 8);
        if (!known) {
            if (ids.size) ids.at[ids.size - 1] = r->expected % 300 ? ',' : '\n';
            ld_text_add(&ids, id.at, 8);
            ld_text_add(&ids, ",", 1);
            ++r->expected;
        }
        text += n;
    }
    if (!ids.size) return ld_fail(error, "Enter the IDs or the addresses of the games.");
    if (ids.failed) { ld_text_free(&ids); return ld_fail(error, "There is not enough memory."); }
    ids.at[ids.size - 1] = 0;
    r->ids = ids.at;
    return LD_OK;
}
void ld_request_clear(ld_request *r) {
    ld_text ids = {r->ids, 0, 0, false};
    ld_text_free(&ids);
    *r = (ld_request){0};
}

static void query(ld_request *r, const char *name, const char *value) {
    const size_t n = strlen(r->path);
    snprintf(r->path + n, sizeof r->path - n, "%c%s=%s", strchr(r->path, '?') ? '&' : '?', name, value);
}
static void query_flag(ld_request *r, const char *name, bool value) { query(r, name, value ? "true" : "false"); }
static void query_choice(ld_request *r, const char *name, ld_choice value) { if (value != LD_ANY) query_flag(r, name, value == LD_YES); }
static void query_number(ld_request *r, const char *name, uint64_t value) {
    char text[24];
    snprintf(text, sizeof text, "%llu", value);
    if (value) query(r, name, text);
}

ld_result ld_plan(const ld_export *w, ld_request *r, ld_error *error) {
    char id[32] = "", other[32] = "";
    const char *typed = w->id ? w->id : "";
    parts p;
    *r = (ld_request){0};
    const bool games = w->kind == LD_USER_GAMES || w->kind == LD_GAMES_BY_ID || w->kind == LD_ARENA_GAMES || w->kind == LD_SWISS_GAMES || w->kind == LD_BOOKMARKS;
    switch (w->kind) {
    case LD_USER_GAMES:
        if (user(typed, id, error) || (w->opponent && *w->opponent && user(w->opponent, other, error))) return LD_FAILED;
        if (w->perfs && *w->perfs && !plain((ld_span){w->perfs, strlen(w->perfs)}, ",")) return ld_fail(error, "%.60s are not kinds of game.", w->perfs);
        if (w->since && w->until && w->since > w->until) return ld_fail(error, "The first day is after the last one.");
        snprintf(r->path, sizeof r->path, "/api/games/user/%s", id);
        snprintf(r->name, sizeof r->name, "lichess_%s", id);
        snprintf(r->missing, sizeof r->missing, "Lichess has no player called %s.", id);
        if (*other) query(r, "vs", other);
        query_choice(r, "rated", w->rated);
        if (w->perfs && *w->perfs) query(r, "perfType", w->perfs);
        if (w->white != LD_ANY) query(r, "color", w->white == LD_YES ? "white" : "black");
        query_choice(r, "analysed", w->analysed);
        break;
    case LD_GAMES_BY_ID:
        if (game_ids(typed, r, error)) return LD_FAILED;
        strcpy(r->path, "/api/games/export/_ids");
        strcpy(r->name, "lichess_games");
        strcpy(r->missing, "Lichess does not know these games.");
        break;
    case LD_ARENA_GAMES: case LD_SWISS_GAMES: case LD_SWISS_REPORT: {
        const bool arena = w->kind == LD_ARENA_GAMES;
        p = after(typed, arena ? "tournament" : "swiss");
        if (short_id(&p, 0, arena ? "arena tournament" : "Swiss tournament", id, error)) return LD_FAILED;
        if (w->kind != LD_SWISS_REPORT && w->player && *w->player && user(w->player, other, error)) return LD_FAILED;
        if (w->kind == LD_SWISS_REPORT) snprintf(r->path, sizeof r->path, "/swiss/%s.trf", id);
        else snprintf(r->path, sizeof r->path, "/api/%s/%s/games", arena ? "tournament" : "swiss", id);
        if (*other) query(r, "player", other);
        snprintf(r->name, sizeof r->name, "lichess_%s_%s", arena ? "tournament" : "swiss", id);
        snprintf(r->missing, sizeof r->missing, "Lichess has no %s tournament with the ID %s.", arena ? "arena" : "Swiss", id);
        break;
    }
    case LD_STUDY: case LD_STUDY_CHAPTER:
        p = after(typed, "study");
        if (short_id(&p, 0, "study", id, error)) return LD_FAILED;
        if (w->kind == LD_STUDY_CHAPTER) {
            if (p.count < 2) return ld_fail(error, "A chapter is given by the address of its page, lichess.org/study/, the ID of the study, a slash and the ID of the chapter.");
            if (short_id(&p, 1, "chapter", other, error)) return LD_FAILED;
            snprintf(r->path, sizeof r->path, "/api/study/%s/%s.pgn", id, other);
        } else snprintf(r->path, sizeof r->path, "/api/study/%s.pgn", id);
        snprintf(r->name, sizeof r->name, "lichess_study_%s", *other ? other : id);
        strcpy(r->missing, "Lichess has no such study, or it is private.");
        break;
    case LD_USER_STUDIES:
        if (user(typed, id, error)) return LD_FAILED;
        snprintf(r->path, sizeof r->path, "/api/study/by/%s/export.pgn", id);
        snprintf(r->name, sizeof r->name, "lichess_studies_%s", id);
        snprintf(r->missing, sizeof r->missing, "Lichess has no player called %s.", id);
        break;
    case LD_BROADCAST: case LD_BROADCAST_ROUND: {
        /* lichess.org/broadcast/name/round-name/ROUND or lichess.org/broadcast/name/BROADCAST */
        const bool round = w->kind == LD_BROADCAST_ROUND;
        p = after(typed, "broadcast");
        const bool of_round = p.count >= 3;
        if (round && p.count == 2) return ld_fail(error, "That is the address of a whole broadcast. Open one of its rounds on Lichess and use the address of that.");
        if (short_id(&p, of_round ? 2 : p.count - 1, round ? "round" : "broadcast", id, error)) return LD_FAILED;
        if (!round && of_round) memcpy(r->round, id, 9);
        else snprintf(r->path, sizeof r->path, round ? "/api/broadcast/round/%s.pgn" : "/api/broadcast/%s.pgn", id);
        snprintf(r->name, sizeof r->name, round ? "lichess_broadcast_round_%s" : "lichess_broadcast_%s", id);
        snprintf(r->missing, sizeof r->missing, "Lichess has no broadcast %swith the ID %s.", round ? "round " : "", id);
        break;
    }
    case LD_IMPORTS:
        strcpy(r->path, "/api/games/export/imports");
        strcpy(r->name, "lichess_imported_games");
        strcpy(r->missing, "Lichess has no imported games for this account.");
        r->needs_token = true;
        break;
    case LD_BOOKMARKS:
        strcpy(r->path, "/api/games/export/bookmarks");
        strcpy(r->name, "lichess_bookmarked_games");
        strcpy(r->missing, "Lichess has no bookmarked games for this account.");
        r->needs_token = true;
        break;
    default: return ld_fail(error, "That is not something Lichess can be asked for.");
    }
    if (w->kind == LD_USER_GAMES || w->kind == LD_BOOKMARKS) {
        query_number(r, "since", w->since);
        query_number(r, "until", w->until);
        query_number(r, "max", w->max);
        if (w->ascending == LD_YES) query(r, "sort", "dateAsc");
        r->expected = w->max;
    }
    if (games) {
        query_flag(r, "clocks", w->clocks);
        query_flag(r, "evals", w->evals);
        query_flag(r, "opening", w->opening);
        if (w->literate && !w->lines && w->kind != LD_ARENA_GAMES && w->kind != LD_SWISS_GAMES) query_flag(r, "literate", true);
        if (w->lines && w->accuracy) query_flag(r, "accuracy", true);
    } else if (w->kind != LD_SWISS_REPORT && w->kind != LD_IMPORTS && !r->round[0]) {
        query_flag(r, "clocks", w->clocks);
        query_flag(r, "comments", w->comments);
        if (w->kind != LD_BROADCAST && w->kind != LD_BROADCAST_ROUND) query_flag(r, "variations", w->variations);
    }
    return LD_OK;
}

bool ld_perfs_for(const ld_filter *f, const char *chosen, char out[256]) {
    static const struct { const char *name; uint32_t speed; } perfs[] = {
        {"ultraBullet", LD_ULTRABULLET}, {"bullet", LD_BULLET}, {"blitz", LD_BLITZ}, {"rapid", LD_RAPID}, {"classical", LD_CLASSICAL},
        {"correspondence", LD_CORRESPONDENCE}, {"chess960", 0}, {"crazyhouse", 0}, {"antichess", 0}, {"atomic", 0}, {"horde", 0},
        {"kingOfTheHill", 0}, {"racingKings", 0}, {"threeCheck", 0}};
    size_t n = 0, left = 0;
    const size_t all = sizeof perfs / sizeof *perfs;
    out[0] = 0;
    for (size_t i = 0; i < all; ++i) {
        if (chosen && *chosen) {
            bool found = false;
            for (const char *c = chosen; *c && !found;) {
                const size_t size = strcspn(c, ",");
                found = ld_same((ld_span){c, size}, perfs[i].name);
                c += size + (c[size] == ',');
            }
            if (!found) { ++left; continue; }
        }
        if (perfs[i].speed ? (f->without_speeds & perfs[i].speed) != 0 : f->standard_only) { ++left; continue; }
        n += (size_t)snprintf(out + n, 256 - n, "%s%s", n ? "," : "", perfs[i].name);
    }
    if (!left) out[0] = 0;
    return n > 0;
}
