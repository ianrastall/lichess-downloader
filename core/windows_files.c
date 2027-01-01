/* Files, hashes and the reading thread, as Windows has them. */
#include "internal.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

wchar_t *ld_wide(const char *text) {
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *wide = size > 0 ? malloc((size_t)size * sizeof *wide) : NULL;
    if (wide && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, size)) { free(wide); return NULL; }
    return wide;
}

ld_result ld_fail_system(ld_error *error, const char *doing, const char *path) {
    const DWORD code = GetLastError();
    wchar_t wide[256] = L"";
    char says[400] = "";
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, wide, 255, NULL);
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, says, sizeof says, NULL, NULL);
    for (size_t n = strlen(says); n && ld_is_space(says[n - 1]);) says[--n] = 0;
    return ld_fail(error, "Could not %s %.200s: %s", doing, ld_base_name(path), *says ? says : "unknown error");
}

/* ---- SHA-256 */
struct ld_sha256 { BCRYPT_HASH_HANDLE hash; };
ld_sha256 *ld_sha256_create(void) {
    ld_sha256 *h = calloc(1, sizeof *h);
    if (h && BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h->hash, NULL, 0, NULL, 0, BCRYPT_HASH_REUSABLE_FLAG) < 0) { free(h); return NULL; }
    return h;
}
bool ld_sha256_add(ld_sha256 *h, const void *data, size_t size) {
    const unsigned char *p = data;
    while (size) {
        const ULONG part = size > 1u << 30 ? 1u << 30 : (ULONG)size;
        if (BCryptHashData(h->hash, (PUCHAR)p, part, 0) < 0) return false;
        p += part;
        size -= part;
    }
    return true;
}
bool ld_sha256_finish(ld_sha256 *h, char hex[65]) {
    unsigned char sum[32];
    hex[0] = 0;
    if (BCryptFinishHash(h->hash, sum, sizeof sum, 0) < 0) return false;
    for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", sum[i]);
    return true;
}
void ld_sha256_destroy(ld_sha256 *h) {
    if (!h) return;
    BCryptDestroyHash(h->hash);
    free(h);
}

/* ---- Output */
enum { Block = 4 << 20 };
struct ld_output { HANDLE file; wchar_t *path, *partial; char name[200]; char *block; size_t waiting; uint64_t size; };

static void output_free(ld_output *o) {
    if (o->file != INVALID_HANDLE_VALUE) CloseHandle(o->file);
    free(o->path);
    free(o->partial);
    free(o->block);
    free(o);
}
ld_output *ld_output_create(const char *path, ld_error *error) {
    static volatile long counter;
    ld_output *o = calloc(1, sizeof *o);
    if (!o) { ld_fail(error, "There is not enough memory."); return NULL; }
    o->file = INVALID_HANDLE_VALUE;
    snprintf(o->name, sizeof o->name, "%.190s", ld_base_name(path));
    o->path = ld_wide(path);
    o->block = malloc(Block);
    const size_t room = o->path ? wcslen(o->path) + 48 : 0;
    o->partial = room ? malloc(room * sizeof(wchar_t)) : NULL;
    if (!o->path || !o->block || !o->partial || !*o->name) {
        output_free(o);
        ld_fail(error, "%.200s cannot be a file.", path);
        return NULL;
    }
    swprintf(o->partial, room, L"%ls.%lu-%ld.partial", o->path, GetCurrentProcessId(), InterlockedIncrement(&counter));
    o->file = CreateFileW(o->partial, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (o->file == INVALID_HANDLE_VALUE) {
        ld_fail_system(error, "make", path);
        output_free(o);
        return NULL;
    }
    return o;
}
static bool put(HANDLE file, const char *data, size_t size) {
    while (size) {
        DWORD written = 0;
        const DWORD part = size > 1u << 30 ? 1u << 30 : (DWORD)size;
        if (!WriteFile(file, data, part, &written, NULL) || !written) return false;
        data += written;
        size -= written;
    }
    return true;
}
static bool flush(ld_output *o) {
    const size_t size = o->waiting;
    o->waiting = 0;
    return put(o->file, o->block, size);
}
ld_result ld_output_write(ld_output *o, const void *data, size_t size, ld_error *error) {
    if (size > Block - o->waiting && !flush(o)) return ld_fail_system(error, "write", o->name);
    if (size >= Block) { if (!put(o->file, data, size)) return ld_fail_system(error, "write", o->name); }
    else { memcpy(o->block + o->waiting, data, size); o->waiting += size; }
    o->size += size;
    return LD_OK;
}
ld_result ld_output_cut(ld_output *o, uint64_t size, ld_error *error) {
    LARGE_INTEGER at;
    if (size > o->size) return ld_fail(error, "%s is not that long.", o->name);
    at.QuadPart = (LONGLONG)size;
    if (!flush(o) || !SetFilePointerEx(o->file, at, NULL, FILE_BEGIN) || !SetEndOfFile(o->file)) return ld_fail_system(error, "write", o->name);
    o->size = size;
    return LD_OK;
}
uint64_t ld_output_size(const ld_output *o) { return o->size; }
ld_result ld_output_commit(ld_output *o, ld_error *error) {
    bool good = flush(o);
    good = good && CloseHandle(o->file);
    if (good) o->file = INVALID_HANDLE_VALUE;
    if (!good || !MoveFileExW(o->partial, o->path, MOVEFILE_REPLACE_EXISTING)) {
        ld_fail_system(error, "save", o->name);
        ld_output_discard(o);
        return LD_FAILED;
    }
    output_free(o);
    return LD_OK;
}
void ld_output_discard(ld_output *o) {
    if (!o) return;
    if (o->file != INVALID_HANDLE_VALUE) CloseHandle(o->file);
    o->file = INVALID_HANDLE_VALUE;
    DeleteFileW(o->partial);
    output_free(o);
}

bool ld_free_name(const char *wanted, char out[LD_PATH]) {
    const char *name = ld_base_name(wanted), *dot = strrchr(name, '.');
    const int stem = (int)(dot && dot != name ? dot - wanted : (ptrdiff_t)strlen(wanted));
    for (int i = 1; i < 10000; ++i) {
        const int size = i == 1 ? snprintf(out, LD_PATH, "%s", wanted) : snprintf(out, LD_PATH, "%.*s (%d)%s", stem, wanted, i, wanted + stem);
        if (size < 0 || size >= LD_PATH) return false;
        wchar_t *wide = ld_wide(out);
        if (!wide) return false;
        const DWORD there = GetFileAttributesW(wide);
        free(wide);
        if (there == INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}
uint64_t ld_free_space(const char *folder) {
    ULARGE_INTEGER room = {0};
    wchar_t *wide = ld_wide(folder);
    const bool known = wide && GetDiskFreeSpaceExW(wide, &room, NULL, NULL);
    free(wide);
    return known ? room.QuadPart : UINT64_MAX;
}

/* ---- Reading ahead. Blocks go round between the thread that fills them and the one that uses them. */
enum { Slots = 4, Read = 4 << 20 };
struct ld_stream {
    HANDLE file, thread;
    ZSTD_DStream *unpacker;
    char *in, *blocks[Slots];
    size_t sizes[Slots];
    SRWLOCK lock;
    CONDITION_VARIABLE changed;
    unsigned filled, used;          /* how many blocks were filled and given back; used trails */
    bool held, stop, ended;         /* held: the user still has the block at `used` */
    ld_result result;
    ld_error error;
    volatile LONG64 done;
    uint64_t total;
    char name[200];
};

static bool stream_read(ld_stream *s, size_t *size) {
    DWORD got = 0;
    if (!ReadFile(s->file, s->in, Read, &got, NULL)) { ld_fail_system(&s->error, "read", s->name); return false; }
    *size = got;
    return true;
}
/* Fills one block. Size 0 is the end. */
static bool stream_fill(ld_stream *s, char *block, size_t *size, ZSTD_inBuffer *in, bool *inside) {
    if (!s->unpacker) {
        DWORD got = 0;
        if (!ReadFile(s->file, block, Block, &got, NULL)) { ld_fail_system(&s->error, "read", s->name); return false; }
        *size = got;
        InterlockedAdd64(&s->done, got);
        return true;
    }
    ZSTD_outBuffer out = {block, Block, 0};
    while (out.pos < out.size) {
        if (in->pos == in->size) {
            in->pos = 0;
            if (!stream_read(s, &in->size)) return false;
            if (!in->size) {
                if (*inside) {
                    /* What is still inside the unpacker may come out without more to read. */
                    const size_t before = out.pos, left = ZSTD_decompressStream(s->unpacker, &out, in);
                    if (!ZSTD_isError(left) && (out.pos > before || !left)) { *inside = left != 0; continue; }
                    ld_fail(&s->error, "%s breaks off before its end.", s->name);
                    return false;
                }
                break;
            }
        }
        const size_t before = in->pos, left = ZSTD_decompressStream(s->unpacker, &out, in);
        if (ZSTD_isError(left)) { ld_fail(&s->error, "%s could not be unpacked: %s.", s->name, ZSTD_getErrorName(left)); return false; }
        *inside = left != 0;
        InterlockedAdd64(&s->done, (LONG64)(in->pos - before));
    }
    *size = out.pos;
    return true;
}
static DWORD WINAPI stream_work(void *context) {
    ld_stream *s = context;
    ZSTD_inBuffer in = {s->in, 0, 0};
    bool inside = false;
    for (;;) {
        AcquireSRWLockExclusive(&s->lock);
        while (!s->stop && s->filled - s->used == Slots) SleepConditionVariableSRW(&s->changed, &s->lock, INFINITE, 0);
        const bool stop = s->stop;
        const unsigned slot = s->filled % Slots;
        ReleaseSRWLockExclusive(&s->lock);
        if (stop) return 0;
        size_t size = 0;
        const bool good = stream_fill(s, s->blocks[slot], &size, &in, &inside);
        AcquireSRWLockExclusive(&s->lock);
        s->sizes[slot] = size;
        if (!good) s->result = LD_FAILED;
        if (good && size) ++s->filled; else s->ended = true;
        ReleaseSRWLockExclusive(&s->lock);
        WakeAllConditionVariable(&s->changed);
        if (!good || !size) return 0;
    }
}

ld_stream *ld_stream_open(const char *path, ld_error *error) {
    ld_stream *s = calloc(1, sizeof *s);
    if (!s) { ld_fail(error, "There is not enough memory."); return NULL; }
    s->file = INVALID_HANDLE_VALUE;
    InitializeSRWLock(&s->lock);
    InitializeConditionVariable(&s->changed);
    snprintf(s->name, sizeof s->name, "%.190s", ld_base_name(path));
    wchar_t *wide = ld_wide(path);
    if (wide) s->file = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    free(wide);
    LARGE_INTEGER size;
    if (s->file == INVALID_HANDLE_VALUE || !GetFileSizeEx(s->file, &size)) { ld_fail_system(error, "open", path); ld_stream_close(s); return NULL; }
    s->total = (uint64_t)size.QuadPart;
    bool memory = (s->in = malloc(Read)) != NULL;
    for (int i = 0; i < Slots; ++i) memory = (s->blocks[i] = malloc(Block)) != NULL && memory;
    const size_t n = strlen(path);
    if (n > 4 && !_stricmp(path + n - 4, ".zst")) {
        s->unpacker = ZSTD_createDStream();
        /* Lichess packs with a long window, which has to be allowed. */
        memory = s->unpacker && !ZSTD_isError(ZSTD_DCtx_setParameter(s->unpacker, ZSTD_d_windowLogMax, 31)) && memory;
    }
    if (memory) s->thread = CreateThread(NULL, 0, stream_work, s, 0, NULL);
    if (!s->thread) { ld_fail(error, "There is not enough memory to read %s.", s->name); ld_stream_close(s); return NULL; }
    return s;
}
ld_result ld_stream_next(ld_stream *s, const char **data, size_t *size, ld_error *error) {
    *data = "";
    *size = 0;
    AcquireSRWLockExclusive(&s->lock);
    if (s->held) { ++s->used; s->held = false; WakeAllConditionVariable(&s->changed); }
    while (s->filled == s->used && !s->ended) SleepConditionVariableSRW(&s->changed, &s->lock, INFINITE, 0);
    ld_result result = LD_OK;
    if (s->filled != s->used) {
        const unsigned slot = s->used % Slots;
        *data = s->blocks[slot];
        *size = s->sizes[slot];
        s->held = true;
    } else if (s->result != LD_OK) {
        result = s->result;
        if (error) *error = s->error;
    }
    ReleaseSRWLockExclusive(&s->lock);
    return result;
}
uint64_t ld_stream_done(const ld_stream *s) { return (uint64_t)s->done; }
uint64_t ld_stream_total(const ld_stream *s) { return s->total; }
void ld_stream_close(ld_stream *s) {
    if (!s) return;
    if (s->thread) {
        AcquireSRWLockExclusive(&s->lock);
        s->stop = true;
        ReleaseSRWLockExclusive(&s->lock);
        WakeAllConditionVariable(&s->changed);
        WaitForSingleObject(s->thread, INFINITE);
        CloseHandle(s->thread);
    }
    if (s->file != INVALID_HANDLE_VALUE) CloseHandle(s->file);
    ZSTD_freeDStream(s->unpacker);
    free(s->in);
    for (int i = 0; i < Slots; ++i) free(s->blocks[i]);
    free(s);
}
