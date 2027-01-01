/* Make the game on the MiSTer, from the player's disc and a release's patch:
 *
 *   setup-vr2 FOLDER
 *
 * FOLDER has the patches in patch/ and the disc in disc/, as its files or as
 * a .gdi or Redump's .bin tracks, which are unpacked there. The disc's own
 * files say which patch is its. Ends with 0 where play-vr2 is there and is the
 * patch's, made now or before, and otherwise says what is missing */
#include "gdi.h"
#include "patch.h"
#include "prskit.h"

#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static char game_path[512], made_path[512], new_path[512];

/* one file is written at a time. MiSTer mounts its card to write at once, where
 * stdio's small pieces go at 1.3 MB a second and these at 5.7 */
static char piece[1 << 20];

static void stop(const char *what, const char *name)
{
    printf("\n%s%s%s\n", what, name ? " " : "", name ? name : "");
    if (*new_path) {
        unlink(new_path);
    }
    exit(1);
}

static void *need(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        stop("The MiSTer is out of memory. Restart it and try again.", NULL);
    }
    return p;
}

static long size_of(const char *path)
{
    struct stat st;
    return stat(path, &st) || !S_ISREG(st.st_mode) ? -1 : (long)st.st_size;
}

static void take(FILE *f, void *to, size_t n, const char *name)
{
    if (fread(to, 1, n, f) != n) {
        stop("Cannot read all of", name);
    }
}

static void show(uint64_t done, uint64_t all)
{
    static int shown = -1;
    int now = (int)(done * 100 / (all ? all : 1));

    if (now != shown) {
        shown = now;
        printf("\r  %d%%", now);
        fflush(stdout);
    }
}

/* ---- the disc's image, unpacked ---- */

/* gdi opens what it unpacks by fdopen, which the linker sends here
 * (-Wl,--wrap=fdopen), for the larger pieces */
FILE *__real_fdopen(int fd, const char *mode);
FILE *__wrap_fdopen(int fd, const char *mode);

FILE *__wrap_fdopen(int fd, const char *mode)
{
    FILE *f = __real_fdopen(fd, mode);

    if (f && *mode == 'w') {
        setvbuf(f, piece, _IOFBF, sizeof piece);
    }
    return f;
}

struct unpack {
    struct gdi *disc;
    const char *to;
    uint64_t left; /* bytes still to unpack */
};

static void count_left(void *context, const char *path, uint32_t size)
{
    struct unpack *u = context;
    char at[1024];

    snprintf(at, sizeof at, "%s/%s", u->to, path);
    if (size_of(at) != (long)size) {
        u->left += size;
    }
}

struct name {
    struct name *next;
    uint32_t size;
    char path[];
};

static void keep_name(void *context, const char *path, uint32_t size)
{
    struct name ***end = context, *name = need(sizeof *name + strlen(path) + 1);

    strcpy(name->path, path);
    name->size = size;
    name->next = NULL;
    **end = name;
    *end = &name->next;
}

/* Redump's tracks come with a .cue, and the library reads a .gdi. Track 3 is
 * always at 45000, and track 2 begins 2 seconds after track 1's end */
static bool write_gdi(const char *disc, char *image, size_t size)
{
    char names[3][256] = {"", "", ""}, path[1024];
    DIR *d = opendir(disc);
    struct dirent *e;
    FILE *f;

    while (d && (e = readdir(d))) {
        const char *track = strcasestr(e->d_name, "(Track ");
        const char *dot = strrchr(e->d_name, '.');
        if (track && dot && !strcasecmp(dot, ".bin") && track[7] >= '1' && track[7] <= '3' && track[8] == ')') {
            snprintf(names[track[7] - '1'], sizeof names[0], "%s", e->d_name);
        }
    }
    if (d) {
        closedir(d);
    }
    if (!*names[0] || !*names[1] || !*names[2]) {
        return false;
    }
    snprintf(path, sizeof path, "%s/%s", disc, names[0]);
    snprintf(image, size, "%s/tracks.gdi", disc);
    f = fopen(image, "w");
    if (!f) {
        stop("Cannot write", image);
    }
    fprintf(f, "3\n1 0 4 2352 \"%s\" 0\n2 %ld 0 2352 \"%s\" 352800\n3 45000 4 2352 \"%s\" 0\n", names[0],
            size_of(path) / 2352 + 150, names[1], names[2]);
    if (fclose(f)) {
        stop("Cannot write", image);
    }
    return true;
}

static bool find_image(const char *disc, char *image, size_t size)
{
    DIR *d = opendir(disc);
    struct dirent *e;
    bool found = false;

    while (d && (e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (dot && !strcasecmp(dot, ".gdi") && e->d_name[0] != '.') {
            if (found) {
                stop("More than one .gdi is in", disc);
            }
            snprintf(image, size, "%s/%s", disc, e->d_name);
            found = true;
        }
    }
    if (d) {
        closedir(d);
    }
    return found || write_gdi(disc, image, size);
}

static void unpack_image(const char *disc)
{
    char image[1024], at[1024];
    struct unpack u = {.to = disc};
    struct name *names = NULL, **end = &names;
    struct statvfs room;
    uint64_t done = 0;
    int error;

    if (!find_image(disc, image, sizeof image)) {
        return;
    }
    error = gdi_open(&u.disc, image);
    if (!error) {
        error = gdi_list(u.disc, "", count_left, &u);
    }
    if (error) {
        printf("\nThe disc image %s does not read: %s\n", image, gdi_strerror(error));
        stop("Look at", u.disc && *gdi_path(u.disc) ? gdi_path(u.disc) : image);
    }
    if (!u.left) {
        gdi_close(u.disc);
        return;
    }
    if (!statvfs(disc, &room) && (uint64_t)room.f_bavail * room.f_frsize < u.left + (128u << 20)) {
        stop("The SD card has too little room. Unpacking the disc takes 1.2 GB in", disc);
    }
    printf("Unpacking the disc, once. This takes some 8 minutes.\n");
    gdi_list(u.disc, "", keep_name, &end);
    for (struct name *name = names, *next; name; name = next) {
        next = name->next;
        snprintf(at, sizeof at, "%s/%s", disc, name->path);
        if (size_of(at) != (long)name->size) {
            unlink(at); /* one cut off in a run before */
            error = gdi_extract(u.disc, name->path, disc);
            if (error) {
                unlink(at);
                printf("\n%s: %s\n", gdi_strerror(error), strerror(errno));
                stop("Cannot unpack", name->path);
            }
            done += name->size;
            show(done, u.left);
        }
        free(name);
    }
    putchar('\n');
    gdi_close(u.disc);
}

/* ---- the patch ---- */

static uint8_t *read_file(const char *disc, const struct patch_file *file)
{
    char path[1024];
    uint8_t *data, sum[32];
    FILE *f;

    snprintf(path, sizeof path, "%s/%s", disc, file->name);
    if (size_of(path) != (long)file->size || !(f = fopen(path, "rb"))) {
        return NULL;
    }
    data = need(file->size);
    take(f, data, file->size, path);
    fclose(f);
    sha256(data, file->size, sum);
    if (memcmp(sum, file->sum, sizeof sum)) {
        free(data);
        return NULL;
    }
    return data;
}

/* the patch made for this disc, by its 1ST_READ.BIN, left open past its files */
static FILE *find_patch(const char *folder, const char *disc, struct patch_head *head, struct patch_file **files)
{
    char at[512], path[1024], known[256] = "";
    DIR *d;
    struct dirent *e;
    FILE *f;

    snprintf(at, sizeof at, "%s/patch", folder);
    d = opendir(at);
    while (d && (e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || strcmp(dot, ".patch") || e->d_name[0] == '.') {
            continue;
        }
        snprintf(path, sizeof path, "%s/%s", at, e->d_name);
        f = fopen(path, "rb");
        if (!f) {
            stop("Cannot read", path);
        }
        take(f, head, sizeof *head, path);
        if (memcmp(head->magic, patch_magic, sizeof head->magic) || head->files > 65536) {
            stop("Not a patch of this release:", path);
        }
        *files = need(head->files * sizeof **files);
        take(f, *files, head->files * sizeof **files, path);
        for (uint32_t i = 0; i < head->files; i++) {
            if (!strcmp((*files)[i].name, "1ST_READ.BIN")) {
                uint8_t *data = read_file(disc, &(*files)[i]);
                if (data) {
                    free(data);
                    closedir(d);
                    return f;
                }
            }
        }
        snprintf(known + strlen(known), sizeof known - strlen(known), "%s%s", *known ? " or " : "", head->disc);
        free(*files);
        fclose(f);
    }
    if (d) {
        closedir(d);
    }
    if (!*known) {
        stop("No patch is in", at);
    }
    printf("\nThe disc in %s is not one this release knows.\n", disc);
    stop("It takes Sonic Adventure,", known);
    return NULL;
}

static bool made(const struct patch_head *head)
{
    uint8_t sum[32];
    FILE *f = size_of(game_path) == (long)head->size ? fopen(made_path, "rb") : NULL;
    bool same = f && fread(sum, 1, sizeof sum, f) == sizeof sum && !memcmp(sum, head->sum, sizeof sum);

    if (f) {
        fclose(f);
    }
    return same;
}

static uint8_t *undo(const struct patch_file *file, uint8_t *data, uint8_t *to)
{
    const char *dot = strrchr(file->name, '.');
    size_t whole = file->whole;

    if (dot && !strcasecmp(dot, ".PRS")) {
        if (prskit_decompress(data, file->size, to, file->whole, &whole, NULL) || whole != file->whole) {
            stop("Cannot unpack", file->name);
        }
    } else {
        memcpy(to, data, file->size);
    }
    return to + whole;
}

int main(int argc, char **argv)
{
    char disc[512], path[1024];
    struct patch_head head;
    struct patch_file *files;
    struct sha256 check;
    struct statvfs room;
    uint8_t *source, *to, *own, sum[32];
    uint32_t *columns, lacking = 0;
    size_t whole = 0, at = 0, used = 0, written = 0;
    FILE *patch, *out;

    if (argc != 2) {
        fputs("usage: setup-vr2 FOLDER\n", stderr);
        return 2;
    }
    snprintf(disc, sizeof disc, "%s/disc", argv[1]);
    snprintf(game_path, sizeof game_path, "%s/play-vr2", argv[1]);
    snprintf(made_path, sizeof made_path, "%s/play-vr2.made", argv[1]);

    snprintf(path, sizeof path, "%s/1ST_READ.BIN", disc);
    if (size_of(path) < 0) {
        unpack_image(disc);
    }
    if (size_of(path) < 0) {
        printf("No disc files. This needs your own copy of Sonic Adventure.\n"
               "Put the disc's .gdi or .cue and its tracks in\n");
        stop(disc, NULL);
    }
    patch = find_patch(argv[1], disc, &head, &files);
    for (uint32_t i = 0; i < head.files; i++) {
        snprintf(path, sizeof path, "%s/%s", disc, files[i].name);
        lacking += size_of(path) != (long)files[i].size;
        whole += files[i].whole;
    }
    if (lacking) { /* an image unpacked only in part, with 1ST_READ.BIN first */
        unpack_image(disc);
    }
    for (uint32_t i = 0; i < head.files; i++) {
        snprintf(path, sizeof path, "%s/%s", disc, files[i].name);
        if (size_of(path) != (long)files[i].size) {
            stop("Missing from the disc's files, or cut off:", path);
        }
    }
    if (made(&head)) {
        return 0;
    }
    if (!statvfs(argv[1], &room) && (uint64_t)room.f_bavail * room.f_frsize < head.size + (16u << 20)) {
        stop("The SD card has too little room. The game takes 100 MB in", argv[1]);
    }

    printf("Making the game for the %s disc, once.\n", head.disc);
    fflush(stdout);
    source = to = need(whole);
    for (uint32_t i = 0; i < head.files; i++) {
        if (files[i].whole) {
            uint8_t *data = read_file(disc, &files[i]);
            if (!data) {
                snprintf(path, sizeof path, "%s/%s", disc, files[i].name);
                stop("Not as on the disc:", path);
            }
            to = undo(&files[i], data, to);
            free(data);
            show((uint64_t)(to - source) / 2, whole); /* half the work */
        }
    }
    columns = need((size_t)head.steps * 12);
    own = need(head.own);
    take(patch, columns, (size_t)head.steps * 12, "the patch");
    take(patch, own, head.own, "the patch");
    fclose(patch);

    /* the old game goes only once the new one is whole */
    unlink(made_path);
    snprintf(new_path, sizeof new_path, "%s/play-vr2.new", argv[1]);
    out = fopen(new_path, "wb");
    if (!out) {
        stop("Cannot write", new_path);
    }
    setvbuf(out, piece, _IOFBF, sizeof piece);
    sha256_start(&check);
    for (uint32_t i = 0; i < head.steps; i++) {
        uint32_t lit = columns[i], copy = columns[head.steps + i];
        size_t from = (at + (size_t)(int32_t)columns[2 * (size_t)head.steps + i]);
        if (lit > head.own - used || from > whole || copy > whole - from || written + lit + copy > head.size) {
            stop("The patch is damaged. Copy the release to the card again.", NULL);
        }
        sha256_add(&check, own + used, lit);
        sha256_add(&check, source + from, copy);
        if (fwrite(own + used, 1, lit, out) != lit || fwrite(source + from, 1, copy, out) != copy) {
            stop("Cannot write", new_path);
        }
        used += lit;
        at = from + copy;
        written += lit + copy;
        show((uint64_t)head.size + written, 2 * (uint64_t)head.size);
    }
    sha256_end(&check, sum);
    if (fflush(out) || fsync(fileno(out)) || fclose(out)) {
        stop("Cannot write", new_path);
    }
    if (written != head.size || memcmp(sum, head.sum, sizeof sum)) {
        stop("The game did not come out right. Copy the release to the card again.", NULL);
    }
    chmod(new_path, 0755);
    if (rename(new_path, game_path)) {
        stop("Cannot write", game_path);
    }
    *new_path = 0;
    out = fopen(made_path, "wb");
    if (!out || fwrite(sum, 1, sizeof sum, out) != sizeof sum || fclose(out)) {
        stop("Cannot write", made_path);
    }
    sync();
    printf("\nThe game is ready.\n");
    return 0;
}
