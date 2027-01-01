#include "internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *ld_version(void) { return LD_VERSION; }

ld_result ld_fail(ld_error *error, const char *format, ...) {
    if (error) {
        va_list list;
        va_start(list, format);
        vsnprintf(error->text, sizeof error->text, format, list);
        va_end(list);
    }
    return LD_FAILED;
}

bool ld_text_reserve(ld_text *text, size_t more) {
    if (text->failed) return false;
    if (more <= text->room - text->size) return true;
    if (more > SIZE_MAX / 4 || text->size > SIZE_MAX / 4) { text->failed = true; return false; }
    size_t room = text->room ? text->room : 256;
    while (room - text->size < more) room *= 2;
    char *at = realloc(text->at, room);
    if (!at) { text->failed = true; return false; }
    text->at = at;
    text->room = room;
    return true;
}
void ld_text_add(ld_text *text, const void *data, size_t size) {
    if (!size || !ld_text_reserve(text, size)) return;
    memcpy(text->at + text->size, data, size);
    text->size += size;
}
void ld_text_puts(ld_text *text, const char *string) { ld_text_add(text, string, strlen(string)); }
void ld_text_format(ld_text *text, const char *format, ...) {
    char line[512];
    va_list list;
    va_start(list, format);
    const int size = vsnprintf(line, sizeof line, format, list);
    va_end(list);
    if (size < 0 || size >= (int)sizeof line) { text->failed = true; return; }
    ld_text_add(text, line, (size_t)size);
}
void ld_text_json(ld_text *text, const char *data, size_t size) {
    ld_text_add(text, "\"", 1);
    for (size_t i = 0; i < size; ++i) {
        const unsigned char c = (unsigned char)data[i];
        if (c == '"' || c == '\\') { ld_text_add(text, "\\", 1); ld_text_add(text, data + i, 1); }
        else if (c < 0x20) ld_text_format(text, "\\u%04x", c);
        else ld_text_add(text, data + i, 1);
    }
    ld_text_add(text, "\"", 1);
}
void ld_text_free(ld_text *text) {
    free(text->at);
    *text = (ld_text){0};
}

const char *ld_base_name(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; ++p) if (*p == '\\' || *p == '/') name = p + 1;
    return name;
}
