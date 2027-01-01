/* Make a release's patch (patch.h), on the PC:
 *
 *   mkpatch DISC GAME NAME PATCH
 *
 * DISC is the folder of all the disc's files and GAME the game built from
 * them. Copies are runs of 8 bytes or more found in any of the disc's .BIN
 * files and .PRS, undone. Files that give little are left out and the search
 * runs again, as the MiSTer holds all that stay in memory at once */
#include "patch.h"
#include "prskit.h"

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

enum { LEAST = 8, TRIES = 64, WORTH = 4096, FILES = 4096, BITS = 24 };

/* The game is searched in pieces of this size at once, one on each core. It is
 * fixed, so that any PC makes the same patch */
#define PIECE ((size_t)1 << 20)

static struct source {
    struct patch_file file;
    uint8_t *bytes; /* what is copied from, PRS undone */
    size_t given;   /* how much of the game came from it */
} files[FILES];
static uint32_t file_count;
static size_t root_length;

static uint32_t *lits, *copies, *moves;
static uint32_t steps;
static uint8_t *own;
static size_t own_size;

static void die(const char *what, const char *name)
{
    fprintf(stderr, "mkpatch: %s%s%s\n", what, name ? ": " : "", name ? name : "");
    exit(1);
}

static void *need(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        die("no memory", NULL);
    }
    return p;
}

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long n;

    if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        die("cannot read", path);
    }
    data = need((size_t)n);
    if (fread(data, 1, (size_t)n, f) != (size_t)n) {
        die("cannot read", path);
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

static int each(const char *path, const struct stat *st, int kind, struct FTW *ftw)
{
    const char *name = path + root_length + 1;
    const char *dot = strrchr(path, '.');
    struct patch_file *file = &files[file_count].file;
    size_t size;
    uint8_t *data;

    (void)st;
    if (kind != FTW_F || path[ftw->base] == '.') {
        return 0;
    }
    if (file_count == FILES || strlen(name) >= sizeof file->name) {
        die("too many files, or too long a name", name);
    }
    strcpy(file->name, name);
    if (dot && (!strcasecmp(dot, ".BIN") || !strcasecmp(dot, ".PRS"))) {
        data = load(path, &size);
        sha256(data, size, file->sum);
        file->whole = (uint32_t)size;
        files[file_count].bytes = data;
        if (!strcasecmp(dot, ".PRS")) {
            size_t whole;
            if (prskit_decompress(data, size, NULL, 0, &whole, NULL)) {
                die("not PRS", name);
            }
            files[file_count].bytes = need(whole);
            prskit_decompress(data, size, files[file_count].bytes, whole, &whole, NULL);
            file->whole = (uint32_t)whole;
            free(data);
        }
        file->size = (uint32_t)size;
    } else {
        file->size = (uint32_t)st->st_size;
    }
    file_count++;
    return 0;
}

static uint32_t key(const uint8_t *p)
{
    uint64_t v;
    memcpy(&v, p, LEAST);
    return (uint32_t)(v * 0x9e3779b97f4a7c15ull >> (64 - BITS));
}

static size_t same(const uint8_t *a, size_t an, const uint8_t *b, size_t bn)
{
    size_t n = 0, most = an < bn ? an : bn;

    for (; n + 8 <= most; n += 8) {
        uint64_t x, y;
        memcpy(&x, a + n, 8);
        memcpy(&y, b + n, 8);
        if (x != y) {
            return n + (size_t)__builtin_ctzll(x ^ y) / 8;
        }
    }
    while (n < most && a[n] == b[n]) {
        n++;
    }
    return n;
}

struct copy {
    uint32_t at, size, from;
};

static void search(const uint8_t *game, size_t size)
{
    size_t total = 0, last = 0, end = 0, pieces = (size + PIECE - 1) / PIECE;
    size_t *starts = need((file_count + 1) * sizeof *starts);
    int32_t *head = need(sizeof *head << BITS), *next;
    struct copy **found = need(pieces * sizeof *found);
    size_t *count = need(pieces * sizeof *count);
    uint8_t *disc;

    for (uint32_t f = 0; f < file_count; f++) {
        starts[f] = total;
        total += files[f].file.whole;
        files[f].given = 0;
    }
    starts[file_count] = total;
    if (total < LEAST || total > INT32_MAX || size > INT32_MAX) {
        die("the disc's files are too few or too large", NULL);
    }
    disc = need(total);
    next = need(total * sizeof *next);
    for (uint32_t f = 0; f < file_count; f++) {
        if (files[f].file.whole) {
            memcpy(disc + starts[f], files[f].bytes, files[f].file.whole);
        }
    }
    memset(head, 0xff, sizeof *head << BITS);
    for (size_t i = total - LEAST + 1; i-- > 0;) {
        uint32_t k = key(disc + i);
        next[i] = head[k];
        head[k] = (int32_t)i;
    }

#pragma omp parallel for schedule(dynamic)
    for (size_t piece = 0; piece < pieces; piece++) {
        size_t at = piece * PIECE, stop = at + PIECE < size ? at + PIECE : size;
        size_t ended = at, on_from = total;
        struct copy *copy = found[piece] = need((PIECE / LEAST + 1) * sizeof *copy);

        count[piece] = 0;
        while (at + LEAST <= stop) {
            size_t best = 0, where = 0, on = on_from + (at - ended);
            int tries = 0;
            if (on < total) { /* on from the last copy, past what the build changed */
                best = same(disc + on, total - on, game + at, stop - at);
                where = on;
            }
            for (int32_t p = head[key(game + at)]; p >= 0 && tries < TRIES; p = next[p], tries++) {
                size_t n;
                /* only one longer than the best so far is of use */
                if (best && ((size_t)p + best >= total || at + best >= stop || disc[(size_t)p + best] != game[at + best])) {
                    continue;
                }
                n = same(disc + p, total - (size_t)p, game + at, stop - at);
                if (n > best + 4) {
                    best = n;
                    where = (size_t)p;
                }
            }
            if (best < LEAST) {
                at++;
                continue;
            }
            copy[count[piece]++] = (struct copy){(uint32_t)at, (uint32_t)best, (uint32_t)where};
            at += best;
            ended = at;
            on_from = where + best;
        }
    }

    steps = 0;
    own_size = 0;
    for (size_t piece = 0; piece < pieces; piece++) {
        for (size_t i = 0; i < count[piece]; i++) {
            struct copy c = found[piece][i];
            uint32_t low = 0, high = file_count;
            lits[steps] = (uint32_t)(c.at - end);
            copies[steps] = c.size;
            moves[steps++] = (uint32_t)(c.from - last);
            memcpy(own + own_size, game + end, c.at - end);
            own_size += c.at - end;
            end = (size_t)c.at + c.size;
            last = (size_t)c.from + c.size;
            while (low < high) { /* the file it begins in */
                uint32_t mid = (low + high) / 2;
                if (starts[mid + 1] <= c.from) {
                    low = mid + 1;
                } else {
                    high = mid;
                }
            }
            files[low].given += c.size;
        }
        free(found[piece]);
    }
    lits[steps] = (uint32_t)(size - end);
    copies[steps] = moves[steps] = 0;
    steps++;
    memcpy(own + own_size, game + end, size - end);
    own_size += size - end;
    free(found);
    free(count);
    free(head);
    free(next);
    free(disc);
    free(starts);
}

static int by_name(const void *a, const void *b)
{
    return strcmp(((const struct source *)a)->file.name, ((const struct source *)b)->file.name);
}

int main(int argc, char **argv)
{
    struct patch_head head = {0};
    size_t size, whole = 0;
    uint32_t used = 0;
    uint8_t *game;
    FILE *out;

    if (argc != 5 || strlen(argv[3]) >= sizeof head.disc) {
        fputs("usage: mkpatch DISC GAME NAME PATCH\n", stderr);
        return 2;
    }
    root_length = strlen(argv[1]);
    if (nftw(argv[1], each, 16, FTW_PHYS)) {
        die("cannot read", argv[1]);
    }
    /* a folder's order is its own, and the same disc gives the same patch */
    qsort(files, file_count, sizeof *files, by_name);
    game = load(argv[2], &size);
    lits = need((size / LEAST + 2) * sizeof *lits);
    copies = need((size / LEAST + 2) * sizeof *copies);
    moves = need((size / LEAST + 2) * sizeof *moves);
    own = need(size);
    search(game, size);
    for (uint32_t i = 0; i < file_count; i++) {
        if (files[i].given < WORTH) {
            files[i].file.whole = 0;
            memset(files[i].file.sum, 0, sizeof files[i].file.sum);
        }
    }
    search(game, size);

    memcpy(head.magic, patch_magic, sizeof head.magic);
    strcpy(head.disc, argv[3]);
    head.files = file_count;
    head.steps = steps;
    head.own = (uint32_t)own_size;
    head.size = (uint32_t)size;
    sha256(game, size, head.sum);
    out = fopen(argv[4], "wb");
    if (!out || fwrite(&head, sizeof head, 1, out) != 1) {
        die("cannot write", argv[4]);
    }
    for (uint32_t i = 0; i < file_count; i++) {
        fwrite(&files[i].file, sizeof files[i].file, 1, out);
    }
    if (ferror(out) || fwrite(lits, 4, steps, out) != steps || fwrite(copies, 4, steps, out) != steps ||
        fwrite(moves, 4, steps, out) != steps || fwrite(own, 1, own_size, out) != own_size || fclose(out)) {
        die("cannot write", argv[4]);
    }
    for (uint32_t i = 0; i < file_count; i++) {
        used += files[i].file.whole != 0;
        whole += files[i].file.whole;
    }
    printf("%s: %zu of the game's %zu bytes from %u of the disc's %u files (%zu bytes), %zu of its own\n", argv[3],
           size - own_size, size, used, file_count, whole, own_size);
    return 0;
}
