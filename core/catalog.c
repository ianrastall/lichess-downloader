/* What database.lichess.org has: its front page lists each monthly file with size and number of games. */
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const ld_set_ids[10] = {"standard", "antichess", "atomic", "chess960", "crazyhouse", "horde", "kingOfTheHill", "racingKings", "threeCheck", "broadcast"};
static const char *const Titles[10] = {"Standard", "Antichess", "Atomic", "Chess960", "Crazyhouse", "Horde", "King of the Hill", "Racing Kings", "Three-check", "Broadcasts"};
enum { MostFiles = 5000 };

ld_catalog *ld_catalog_create(void) { return calloc(1, sizeof(ld_catalog)); }
void ld_catalog_destroy(ld_catalog *c) {
    if (!c) return;
    for (size_t i = 0; i < c->count; ++i) free(c->sets[i].files);
    free(c);
}

/* Can be a file name as it is, and nothing else. */
bool ld_safe_name(const char *name) {
    const size_t n = strlen(name);
    if (!n || n > 120 || *name == '.') return false;
    for (size_t i = 0; i < n; ++i) if (!ld_is_letter(name[i]) && !ld_is_digit(name[i]) && name[i] != '_' && name[i] != '-' && name[i] != '.') return false;
    return true;
}
/* "lichess_db_standard_rated_2026-09.pgn.zst" has "2026-09". */
static bool month_of(const char *name, char month[8]) {
    const size_t n = strlen(name);
    if (n < 15 || strcmp(name + n - 8, ".pgn.zst")) return false;
    const char *m = name + n - 15;
    for (int i = 0; i < 7; ++i) if (i == 4 ? m[i] != '-' : !ld_is_digit(m[i])) return false;
    memcpy(month, m, 7);
    month[7] = 0;
    return true;
}
static uint64_t count_read(ld_span text) {
    uint64_t v = 0;
    for (size_t i = 0; i < text.size && v < UINT64_MAX / 100; ++i) if (ld_is_digit(text.at[i])) v = v * 10 + (uint64_t)(text.at[i] - '0');
    return v;
}
/* "29.2 GB", in thousands. */
static uint64_t size_read(ld_span text) {
    char line[32];
    snprintf(line, sizeof line, "%.*s", (int)(text.size < 31 ? text.size : 31), text.at);
    char *unit;
    const double number = strtod(line, &unit);
    while (*unit == ' ') ++unit;
    const char u = ld_lower(*unit);
    const double scale = u == 'k' ? 1e3 : u == 'm' ? 1e6 : u == 'g' ? 1e9 : u == 't' ? 1e12 : u == 'b' ? 1 : 0;
    const double size = number * scale;
    return size > 0 && size < 1e18 ? (uint64_t)(size + .5) : 0;
}

static bool add_file(ld_catalog *c, const char *id, const char *name, uint64_t size, uint64_t games) {
    char month[8];
    if (!ld_safe_name(id) || strlen(id) >= sizeof c->sets->id || !ld_safe_name(name) || !month_of(name, month)) return false;
    ld_set *set = NULL;
    for (size_t i = 0; i < c->count; ++i) if (!strcmp(c->sets[i].id, id)) set = &c->sets[i];
    if (!set) {
        if (c->count == sizeof c->sets / sizeof *c->sets) return false;
        set = &c->sets[c->count++];
        *set = (ld_set){0};
        strcpy(set->id, id);
        strcpy(set->title, id);         /* a variant that is new to us */
        for (int i = 0; i < 10; ++i) if (!strcmp(ld_set_ids[i], id)) strcpy(set->title, Titles[i]);
        set->group = !strcmp(id, "standard") ? LD_STANDARD : !strcmp(id, "broadcast") ? LD_BROADCASTS : LD_VARIANTS;
    }
    for (size_t i = 0; i < set->count; ++i) if (!strcmp(set->files[i].name, name)) return true;
    if (set->count == set->room) {
        const size_t room = set->room ? set->room * 2 : 256;
        ld_file *files = room <= MostFiles * 2 ? realloc(set->files, room * sizeof *files) : NULL;
        if (!files) return false;
        set->files = files;
        set->room = room;
    }
    ld_file *f = &set->files[set->count++];
    *f = (ld_file){.size = size, .games = games};
    strcpy(f->name, name);
    strcpy(f->month, month);
    return true;
}
static int newest(const void *a, const void *b) { return strcmp(((const ld_file *)b)->month, ((const ld_file *)a)->month); }
static int by_group(const void *a, const void *b) {
    const ld_set *x = a, *y = b;
    return x->group != y->group ? (int)x->group - (int)y->group : strcmp(x->title, y->title);
}
static void order(ld_catalog *c) {
    for (size_t i = 0; i < c->count; ++i) qsort(c->sets[i].files, c->sets[i].count, sizeof(ld_file), newest);
    qsort(c->sets, c->count, sizeof *c->sets, by_group);
}

/* The n-th cell of a row, without tags around it. */
static ld_span cell(const char *row, const char *end, int n) {
    const char *p = row;
    for (;; --n) {
        p = strstr(p, "<td");
        if (!p || p >= end) return (ld_span){"", 0};
        p = strchr(p, '>');
        if (!p || p >= end) return (ld_span){"", 0};
        ++p;
        if (!n) break;
    }
    while (p < end && ld_is_space(*p)) ++p;
    const char *stop = p;
    while (stop < end && *stop != '<') ++stop;
    return (ld_span){p, (size_t)(stop - p)};
}
/* "<strong>6,217,718</strong>" soon after a mark */
static uint64_t strong_after(const char *html, const char *mark) {
    const char *at = strstr(html, mark), *open = at ? strstr(at, "<strong>") : NULL;
    if (!open || open - at > 2000) return 0;
    open += 8;
    return count_read((ld_span){open, strcspn(open, "<")});
}

bool ld_catalog_read_page(ld_catalog *c, const char *html) {
    for (const char *row = html; (row = strstr(row, "<tr")) != NULL;) {
        const char *end = strstr(row, "</tr>");
        if (!end) end = row + strlen(row);
        for (const char *p = row; (p = strstr(p, "href=\"")) != NULL && p < end;) {
            p += 6;
            char link[200], *slash;
            const size_t n = strcspn(p, "\"");
            if (n < 5 || n >= sizeof link) continue;
            memcpy(link, p, n);
            link[n] = 0;
            char *folder = !strncmp(link, "./", 2) ? link + 2 : link;
            if (strcmp(link + n - 4, ".zst") || strstr(link, "://") || !(slash = strchr(folder, '/'))) continue;
            *slash = 0;
            add_file(c, folder, slash + 1, size_read(cell(row, end, 1)), count_read(cell(row, end, 2)));
            break;
        }
        row = end;
    }
    c->puzzles = strong_after(html, "id=\"puzzles\"");
    c->evaluations = strong_after(html, "id=\"evals\"");
    order(c);
    return c->count > 0;
}

/* Should the page change beyond recognition: list.txt has addresses and counts.txt the numbers of games. */
bool ld_catalog_read_lists(ld_catalog *c, const char *id, const char *list, const char *counts) {
    bool some = false;
    while (*list) {
        const size_t n = strcspn(list, "\r\n");
        char name[128];
        size_t from = n;
        while (from && list[from - 1] != '/') --from;
        if (from && n - from < sizeof name) {
            memcpy(name, list + from, n - from);
            name[n - from] = 0;
            uint64_t games = 0;
            const char *line = counts && *name ? strstr(counts, name) : NULL;
            if (line && line[n - from] == ' ') games = count_read((ld_span){line + (n - from), strcspn(line + (n - from), "\r\n")});
            some |= add_file(c, id, name, 0, games);
        }
        list += n;
        list += strspn(list, "\r\n");
    }
    order(c);
    return some;
}

bool ld_checksum_in(const char *list, const char *name, char hex[65]) {
    const size_t length = strlen(name);
    hex[0] = 0;
    while (*list) {
        const size_t n = strcspn(list, "\r\n");
        size_t i = 0;
        while (i < n && (ld_is_digit(list[i]) || (ld_lower(list[i]) >= 'a' && ld_lower(list[i]) <= 'f'))) ++i;
        size_t at = i;
        while (at < n && (list[at] == ' ' || list[at] == '*' || list[at] == '\t')) ++at;
        if (i == 64 && at > i && n - at == length && !memcmp(list + at, name, length)) {
            for (i = 0; i < 64; ++i) hex[i] = ld_lower(list[i]);
            hex[64] = 0;
            return true;
        }
        list += n;
        list += strspn(list, "\r\n");
    }
    return false;
}
