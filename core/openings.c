#include "internal.h"
#include <string.h>

/* eco, name and pgn become eco, name, pgn, uci and epd, as the build of the repository makes them. */
static ld_result opening(ld_span line, int volume, int number, bool json, ld_text *out, ld_error *error) {
    ld_span c[3];
    size_t at = 0;
    for (int i = 0; i < 3; ++i) {
        if (at > line.size) return ld_fail(error, "%c.tsv, line %d: there should be three columns.", 'a' + volume, number);
        const size_t size = ld_find_byte(line.at + at, line.size - at, '\t');
        c[i] = (ld_span){line.at + at, size};
        at += size + 1;
    }
    static const char start[] = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    ld_board board;
    ld_text uci = {0};
    char epd[100];
    ld_board_read(&board, start, sizeof start - 1);
    for (size_t i = 0; i < c[2].size;) {
        size_t end = i + ld_find_byte(c[2].at + i, c[2].size - i, ' ');
        size_t from = i;
        while (from < end && ld_is_digit(c[2].at[from])) ++from;
        while (from < end && c[2].at[from] == '.') ++from;
        ld_move move;
        char text[6];
        if (from < end) {
            if (!ld_board_play_san(&board, c[2].at + from, end - from, &move)) {
                ld_text_free(&uci);
                return ld_fail(error, "%c.tsv, line %d: the moves cannot be played.", 'a' + volume, number);
            }
            ld_move_uci(move, text);
            if (uci.size) ld_text_add(&uci, " ", 1);
            ld_text_puts(&uci, text);
        }
        i = end + 1;
    }
    ld_board_epd(&board, epd);
    const ld_span all[5] = {c[0], c[1], c[2], {uci.at ? uci.at : "", uci.size}, {epd, strlen(epd)}};
    static const char *const names[5] = {"{\"eco\":", ",\"name\":", ",\"pgn\":", ",\"uci\":", ",\"epd\":"};
    for (int i = 0; i < 5; ++i) {
        if (json) { ld_text_puts(out, names[i]); ld_text_json(out, all[i].at, all[i].size); }
        else { if (i) ld_text_add(out, "\t", 1); ld_text_add(out, all[i].at, all[i].size); }
    }
    ld_text_puts(out, json ? "}" : "\n");
    out->failed |= uci.failed;
    ld_text_free(&uci);
    return LD_OK;
}

ld_result ld_openings(const char *const tables[5], ld_table format, ld_output *output, uint64_t *count, ld_error *error) {
    ld_text out = {0};
    ld_result result = LD_OK;
    const bool json = format == LD_JSON;
    *count = 0;
    ld_text_puts(&out, json ? "[\n" : "eco\tname\tpgn\tuci\tepd\n");
    for (int v = 0; v < 5 && result == LD_OK; ++v) {
        const char *text = tables[v];
        const size_t size = strlen(text);
        if (strncmp(text, "eco\tname\tpgn", 12)) { result = ld_fail(error, "%c.tsv is not the table of openings it should be.", 'a' + v); break; }
        int number = 1;
        for (size_t at = ld_find_byte(text, size, '\n') + 1; at < size && result == LD_OK;) {
            ld_span line = {text + at, ld_find_byte(text + at, size - at, '\n')};
            at += line.size + 1;
            ++number;
            if (line.size && line.at[line.size - 1] == '\r') --line.size;
            if (!line.size) continue;
            if (json && *count) ld_text_puts(&out, ",\n");
            result = opening(line, v, number, json, &out, error);
            ++*count;
        }
    }
    if (json) ld_text_puts(&out, "\n]\n");
    if (result == LD_OK && out.failed) result = ld_fail(error, "There is not enough memory.");
    if (result == LD_OK) result = ld_output_write(output, out.at, out.size, error);
    ld_text_free(&out);
    return result;
}
