/*
 * The flash store (pico_shared's flashstore_core.c with s16/s16_flash.c) on
 * the host: every complete variant of
 * every set under <romroot>/<folder> is copied into a flash of its own (16 MB
 * of memory, 0xff when erased) through the buffers the board gives, each of
 * exactly its size (ASan), and each part is compared with s16_load's.
 *
 *   ./hosttest/s16_storetest <romroot> [--room KB] [--only FOLDER] [--window BYTES] [--slots N] [--out FILE]
 *
 * --room KB    the slot's room (default: all of the 16 MB but the first
 *              MB): with 3008 a 4 MB Pico 2's, the large sets must not fit
 * --only F     only the set in folder F
 * --out FILE   write the slot of the last set copied to FILE, as the board's
 *              flash holds it: to flash through the probe at the store's
 *              address (picoflash.sh -a), for a board test without the card
 *
 * Also checks: a byte changed in the copy makes it invalid; the flash is
 * programmed only where it is erased; every block is erased once a copy.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "s16.h"
#include "flashstore_core.h"

const char *__asan_default_options(void)
{
    return "detect_leaks=0";
}

/* --- stdio s16_io_t (as s16_host's) ------------------------------------------ */
static int host_list_dir(void *ctx, const char *dir, s16_dir_cb cb, void *arg)
{
    (void)ctx;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (e->d_name[0] == '.')
            continue;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0)
            continue;
        cb(arg, e->d_name, (uint32_t)st.st_size, S_ISDIR(st.st_mode));
    }
    closedir(d);
    return 1;
}
static void *host_open(void *ctx, const char *path)
{
    (void)ctx;
    return fopen(path, "rb");
}
static uint32_t host_size(void *ctx, void *f)
{
    (void)ctx;
    long cur = ftell((FILE *)f);
    fseek((FILE *)f, 0, SEEK_END);
    long n = ftell((FILE *)f);
    fseek((FILE *)f, cur, SEEK_SET);
    return (uint32_t)n;
}
static uint64_t bytes_read;
static int host_read_at(void *ctx, void *f, uint32_t ofs, void *buf, uint32_t len)
{
    (void)ctx;
    if (fseek((FILE *)f, ofs, SEEK_SET) != 0)
        return -1;
    const int n = (int)fread(buf, 1, len, (FILE *)f);
    if (n > 0)
        bytes_read += (uint64_t)n;
    return n;
}
static void host_close(void *ctx, void *f)
{
    (void)ctx;
    fclose((FILE *)f);
}
static uint32_t scratch_now, scratch_peak;
static void *scratch_alloc(void *ctx, uint32_t size)
{
    (void)ctx;
    uint32_t *p = malloc(size + 8);
    p[0] = size;
    scratch_now += size;
    if (scratch_now > scratch_peak)
        scratch_peak = scratch_now;
    return p + 2;
}
static void scratch_free(void *ctx, void *p)
{
    (void)ctx;
    uint32_t *h = (uint32_t *)p - 2;
    scratch_now -= h[0];
    free(h);
}
static const s16_io_t io = {NULL, host_list_dir, host_open, host_size, host_read_at, host_close, scratch_alloc,
                           scratch_free};

/* --- the flash ----------------------------------------------------------------- */
#define FLASH_SIZE (16u * 1024 * 1024)
static uint8_t *flash;
static uint32_t erases, programs, bad;

static void f_erase(void *ctx, uint32_t ofs, uint32_t len)
{
    (void)ctx;
    if (ofs % FS_BLOCK || len % FS_BLOCK || ofs + len > FLASH_SIZE)
    {
        printf("  BAD erase %08x %u\n", ofs, len);
        bad++;
        return;
    }
    memset(flash + ofs, 0xff, len);
    erases += len / FS_BLOCK;
}

static void f_program(void *ctx, uint32_t ofs, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    if (ofs % 256 || len % 256 || ofs + len > FLASH_SIZE)
    {
        printf("  BAD program %08x %u\n", ofs, len);
        bad++;
        return;
    }
    for (uint32_t i = 0; i < len; i++)
        if (flash[ofs + i] != 0xff)
        {
            printf("  BAD program over unerased flash at %08x\n", ofs + i);
            bad++;
            return;
        }
    memcpy(flash + ofs, data, len);
    programs += len / 256;
}

static void *exact(uint32_t n)
{
    return malloc(n); /* ASan: any overrun of a buffer the board gives is caught */
}

static void *ref_alloc(uint32_t n)
{
    return malloc(n);
}

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: %s <romroot> [--room KB] [--only FOLDER]\n", argv[0]);
        return 2;
    }
    const char *root = argv[1];
    uint32_t room = FLASH_SIZE - 0x100000;
    const char *only = NULL;
    const char *out = NULL;
    uint32_t last_need = 0;
    for (int a = 2; a < argc; a++)
    {
        if (!strcmp(argv[a], "--room") && a + 1 < argc)
            room = (uint32_t)atoi(argv[++a]) * 1024u;
        else if (!strcmp(argv[a], "--only") && a + 1 < argc)
            only = argv[++a];
        else if (!strcmp(argv[a], "--out") && a + 1 < argc)
            out = argv[++a];
    }
    flash = malloc(FLASH_SIZE);
    memset(flash, 0xff, FLASH_SIZE);

    fs_flash_t fl;
    memset(&fl, 0, sizeof(fl));
    fl.offset = 0x100000;
    fl.base = flash + fl.offset;
    fl.room = room;
    fl.erase = f_erase;
    fl.program = f_program;

    /* the smallest window the board gives: the framebuffer's top rows
     * (61,440 bytes) less the buffers carved from them */
    uint32_t window_size = 61440 - FS_STREAM_STATE - FS_STREAM_CHUNK - (uint32_t)((sizeof(fs_locs_t) + 7) & ~7u) -
                           S16_KEY_BYTES;
    for (int a = 2; a < argc; a++)
        if (!strcmp(argv[a], "--window") && a + 1 < argc)
            window_size = (uint32_t)atoi(argv[a + 1]);
    fs_work_t work;
    memset(&work, 0, sizeof(work));
    work.locs = exact(sizeof(fs_locs_t));
    work.extra = exact(S16_KEY_BYTES);
    int slots = 1;
    for (int a = 2; a < argc; a++)
        if (!strcmp(argv[a], "--slots") && a + 1 < argc)
            slots = atoi(argv[a + 1]);
    for (int k = 0; k < slots && k < FS_MAX_SLOTS; k++)
        fs_stream_slot(&work.stream, k, exact(FS_STREAM_DICT), exact(FS_STREAM_STATE), exact(FS_STREAM_CHUNK));
    uint8_t *window = exact(window_size);
    printf("window %u bytes, dictionary %u, inflate state %u, chunk %u, locations %u, key %u\n", window_size,
           FS_STREAM_DICT, FS_STREAM_STATE, FS_STREAM_CHUNK, (unsigned)sizeof(fs_locs_t), S16_KEY_BYTES);

    int fails = 0, copies = 0;
    for (int s = 0; s < S16_SET_COUNT; s++)
    {
        const s16_set_info_t *si = &s16_sets[s];
        if (only && strcmp(only, si->folder))
            continue;
        char dir[512];
        snprintf(dir, sizeof(dir), "%s/%s", root, si->folder);
        const s16_files_t found = s16_probe((s16_set_id_t)s, &io, dir);
        for (int v = 0; v < si->nvariants; v++)
        {
            const s16_files_t want = s16_variant_files((s16_set_id_t)s, v);
            if ((found & want) != want)
                continue;
            fs_set_t set;
            s16_flash_ctx_t ctx;
            s16_flash_set(&set, &ctx, (s16_set_id_t)s, v, &io, dir);
            set.work = &work;
            const uint32_t need = fs_need(&set);
            printf("%-14s %-10s need %5u KB: ", si->folder, si->variant_set[v], need / 1024);
            fflush(stdout);

            /* the reference: s16_load's parts */
            const uint8_t *ref[S16_P_COUNT];
            uint32_t ref_size[S16_P_COUNT];
            if (s16_load((s16_set_id_t)s, v, &io, dir, ref_alloc, free, ref, ref_size) != want)
            {
                printf("s16_load FAILED\n");
                fails++;
                continue;
            }

            erases = programs = bad = 0;
            bytes_read = 0;
            work.stream.bytes = 0;
            scratch_peak = scratch_now;
            const double t0 = now_s();
            const int r = fs_write(&fl, &set, window, window_size);
            const double t1 = now_s();
            if (need > room)
            {
                printf("does not fit: %s\n", r == FS_NOROOM ? "refused, ok" : "NOT REFUSED");
                if (r != FS_NOROOM)
                    fails++;
            }
            else if (r != FS_OK)
            {
                printf("write FAILED (%d)\n", r);
                fails++;
            }
            else
            {
                copies++;
                last_need = need;
                const uint8_t *parts[S16_P_COUNT];
                uint32_t sizes[S16_P_COUNT];
                fs_parts(&fl, &set, parts, sizes);
                int diff = 0;
                uint32_t total = 0;
                for (int p = 0; p < S16_P_COUNT; p++)
                {
                    total += sizes[p];
                    if (sizes[p] != ref_size[p] || (sizes[p] && memcmp(parts[p], ref[p], sizes[p])))
                    {
                        uint32_t at = 0;
                        while (sizes[p] == ref_size[p] && at < sizes[p] && parts[p][at] == ref[p][at])
                            at++;
                        printf("\n  part %d differs (size %u vs %u, first at %u)", p, sizes[p], ref_size[p], at);
                        diff = 1;
                    }
                }
                /* a changed byte: the copy is no longer valid; put back: valid */
                const uint32_t poke = (uint32_t)(parts[S16_P_SPRITES] - flash) + sizes[S16_P_SPRITES] / 2;
                flash[poke] ^= 0x01;
                const int caught = !fs_valid(&fl, &set);
                flash[poke] ^= 0x01;
                const int back = fs_valid(&fl, &set);
                const int holds = fs_holds(&fl, &set);
                printf("%s; data %u KB, inflated %.1f MB (%.1fx), read %.1f MB, %u blocks erased (%u), "
                       "loader scratch peak %u B, %.2f s%s%s%s%s\n",
                       diff ? "PARTS DIFFER" : "parts equal", total / 1024, work.stream.bytes / 1048576.0,
                       work.stream.bytes / (double)total, bytes_read / 1048576.0, erases, need / FS_BLOCK,
                       scratch_peak - scratch_now, t1 - t0, caught ? "" : ", CORRUPTION NOT CAUGHT",
                       back ? "" : ", NOT VALID", holds ? "" : ", HEADER WRONG",
                       bad ? ", BAD FLASH OPERATIONS" : "");
                if (diff || !caught || !back || !holds || bad || erases != need / FS_BLOCK)
                    fails++;
            }
            for (int p = 0; p < S16_P_COUNT; p++)
                if (ref[p])
                    free((void *)ref[p]);
        }
    }
    printf("%d copies, %d failures\n", copies, fails);
    if (out && last_need)
    {
        FILE *f = fopen(out, "wb");
        if (!f || fwrite(flash + fl.offset, 1, last_need, f) != last_need)
            fails++;
        if (f)
            fclose(f);
        printf("slot written to %s: %u KB\n", out, last_need / 1024);
    }
    return fails ? 1 : 0;
}
