/*
 * Host harness for the System 16B core: loads a set through the same loader as
 * the firmware, runs it, dumps frames as PPM and the audio as WAV, or plays
 * it in a window (live mode).
 *
 *   ./hosttest/s16_host <romroot> [set] <frames> <dump-every-N> [outdir] [options]
 *
 * <romroot> holds the set folders as on the SD card (GOLDNAXE, AURAIL, ...);
 * [set] is a folder or MAME's set name.
 *
 * Options:
 *   --variant N    the version of the set (see s16_sets.c); by default the
 *                  first one found
 *   --wav FILE     write the audio (stereo, 16-bit, 44.1 kHz)
 *   --coin F       insert a coin at frame F (held for 6 frames)
 *   --start F      press 1P start at frame F (held for 6 frames)
 *   --play F       from frame F: walk right, attack and jump
 *   --keys F:MASK  hold inputs MASK (S16_IN_*, hex) from frame F for 6 frames
 *   --video FILE   every frame, as raw RGB24 (320x240), for
 *                  ffmpeg -f rawvideo -pix_fmt rgb24 -s 320x240 -r 60 -i FILE
 *   --only ym|upd  hear only one of the chips
 *   --profile FILE write what the 68000 ran: instructions per 4 KB page of
 *                  its ROM (FILE.pages) and per handler of its core
 *                  (FILE.handlers) and per PC (FILE.pcs), most first
 *   --profile-from F  only from frame F on (after the boot's test)
 *   --switch F     at frame F, quit the game and start the next set found
 *                  (as the board's menu of sets does)
 *   --layers MASK  draw only these: bit 0 the text, 1 the foreground, 2 the
 *                  background, 3 the sprites
 *   --trace F      print the CPUs' PCs at the end of frames F..F+59
 *   --dumpram F    write the RAM, video RAM and palette at the end of frame
 *                  F (outdir/ram_F_*.bin)
 *   --dsw1 N       the DIP switches of DSW1, instead of the set's default
 *   --dsw2 N, --dsw3 N  the same for DSW2 and DSW3 (N in decimal or 0x hex)
 *   --store        run from a copy made by the flash store (flashstore_core.c) in a
 *                  flash of its own, as a board without PSRAM does
 *   --hash FILE    write, per frame, a CRC32 of the 68000's RAM and the video
 *                  RAM, for comparing two builds of the core
 *
 * Every dumped frame is outdir/frame_NNNNN.ppm (320x240, the canvas the board
 * shows, the 224 rows of the picture in the middle). A summary line per second reports the time spent per frame and what
 * the machine did.
 *
 * Live mode (built with SDL2, see build.sh):
 *
 *   ./hosttest/s16_host <romroot> [set] [frames] [dump-every-N] [outdir] --live [options]
 *
 * shows the frames in a window, plays the sound and reads the keyboard, in
 * real time. Without a frame count it runs until the window is closed; frames
 * are dumped with F12, and every Nth when N is given. Scripted input is ORed
 * with the keyboard, and --wav and --video record what was played.
 *   --scale N      window size, N times the picture (default 3)
 *   --mute         no sound output; paced on a timer
 * The keys are those of a USB keyboard on the board, mapped as on the board
 * (s16_input.c, a keyboard plays as a NES pad): arrows joystick, Z button 1
 * (Golden Axe: attack), X button 2 (jump), C or V button 3 (magic; Altered
 * Beast swaps 2 and 3: X jumps, C or V kicks), A coin (when released), S
 * start; also MAME's 5 coin, 1 start, 2 two player start.
 * A+S resets the game (the board opens its settings menu). Space pauses, N
 * steps a frame while paused, Tab (held) fast-forwards, F12 dumps the frame
 * on screen, Esc quits.
 *
 * From pico-salamander's sal_host.c.
 */
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "s16.h"
#include "s16_input.h"
#include "s16_internal.h" /* --dumpram, --hash */
#include "flashstore_core.h" /* --store */
#include "miniz.h"
#if HOST_SDL
#include "host_sdl.h"
#endif

#define SAMPLERATE 44100
#define SAMPLES_PER_FRAME 735
#define MAX_KEYS 64
#define CANVAS_W 320
#define CANVAS_H 240
#define MAX_PIXELS (CANVAS_W * CANVAS_H)
static const int canvas_w = CANVAS_W, canvas_h = CANVAS_H;

/* --profile: the 68000's instructions per ROM page and per handler, from
 * Musashi's instruction hook (S16_M68K_PROFILE, m68kconf.h) */
#include "s16_m68k_dispatch.h"
#include "s16_m68k_names.h"
static int profiling;
static uint32_t page_count[128];
static uint32_t handler_count[S16_M68K_NHANDLERS];
static uint32_t pc_count[0x80000 / 2];
extern const uint16_t *s16_fetch_page[256];
/* --framelog: per frame, the instructions run and those fetched from ROM
 * pages not copied into SRAM (from PSRAM on the board) */
static FILE *framelog;
static const uint8_t *rom_lo, *rom_hi;
static uint32_t frame_insns, frame_cold, frame_coldh;
static uint8_t handler_hot[S16_M68K_NHANDLERS]; /* in musashi/hot_handlers.txt */
void s16_m68k_profile_hook(unsigned int pc)
{
    pc &= 0xffffff;
    if (framelog)
    {
        frame_insns++;
        const uint8_t *pg = (const uint8_t *)s16_fetch_page[(pc >> 12) & 0xff];
        if (pc < 0x100000 && pg >= rom_lo && pg < rom_hi)
            frame_cold++;
        const unsigned op = s16_fetch_page[(pc >> 12) & 0xff][(pc & 0xfff) >> 1];
        if (!handler_hot[s16_m68k_index[op]])
            frame_coldh++;
    }
    if (!profiling)
        return;
    if (pc < 0x80000)
    {
        page_count[pc >> 12]++;
        pc_count[pc >> 1]++;
    }
    const unsigned op = s16_fetch_page[(pc >> 12) & 0xff][(pc & 0xfff) >> 1];
    handler_count[s16_m68k_index[op]]++;
}

static int cmp_desc(const void *a, const void *b, const uint32_t *counts)
{
    const uint32_t ca = counts[*(const int *)a], cb = counts[*(const int *)b];
    return ca < cb ? 1 : ca > cb ? -1 : 0;
}
static int cmp_pages(const void *a, const void *b)
{
    return cmp_desc(a, b, page_count);
}
static int cmp_handlers(const void *a, const void *b)
{
    return cmp_desc(a, b, handler_count);
}

static void write_profile(const char *base)
{
    char path[1100];
    static int idx[S16_M68K_NHANDLERS];
    uint64_t total = 0;
    for (int i = 0; i < 128; i++)
    {
        idx[i] = i;
        total += page_count[i];
    }
    qsort(idx, 128, sizeof(int), cmp_pages);
    snprintf(path, sizeof(path), "%s.pages", base);
    FILE *f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# instructions fetched per 4 KB page of the ROM, most first: page count share\n");
        uint64_t acc = 0;
        for (int i = 0; i < 128 && page_count[idx[i]]; i++)
        {
            acc += page_count[idx[i]];
            fprintf(f, "%3d %10u %5.1f%% (%5.1f%% so far)\n", idx[i], page_count[idx[i]],
                    100.0 * page_count[idx[i]] / (double)total, 100.0 * acc / (double)total);
        }
        fclose(f);
    }
    for (int i = 0; i < S16_M68K_NHANDLERS; i++)
        idx[i] = i;
    qsort(idx, S16_M68K_NHANDLERS, sizeof(int), cmp_handlers);
    snprintf(path, sizeof(path), "%s.handlers", base);
    f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# instructions per handler of the 68000 core, most first (for tools/m68k_dispatch.py --hot)\n");
        uint64_t acc = 0;
        for (int i = 0; i < S16_M68K_NHANDLERS && handler_count[idx[i]]; i++)
        {
            acc += handler_count[idx[i]];
            fprintf(f, "%-32s # %10u %5.1f%% (%5.1f%% so far)\n", s16_m68k_names[idx[i]], handler_count[idx[i]],
                    100.0 * handler_count[idx[i]] / (double)total, 100.0 * acc / (double)total);
        }
        fclose(f);
    }
    snprintf(path, sizeof(path), "%s.pcs", base);
    f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# instructions per PC, the 200 most run: pc count share\n");
        for (int k = 0; k < 200; k++)
        {
            int best = 0;
            for (int i = 1; i < 0x30000; i++)
                if (pc_count[i] > pc_count[best])
                    best = i;
            if (!pc_count[best])
                break;
            fprintf(f, "%06x %10u %5.2f%%\n", best * 2, pc_count[best], 100.0 * pc_count[best] / (double)total);
            pc_count[best] = 0;
        }
        fclose(f);
    }
    printf("profile: %llu instructions, %s.pages, %s.handlers and %s.pcs written\n", (unsigned long long)total, base,
           base, base);
}

#if S16_FRAME_STATS
/* the core's profiling (s16_internal.h): nanoseconds here */
uint32_t s16_cycles(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000000ull + ts.tv_nsec);
}
#endif

extern int s16_snd_mask;
/* --ymlog: the YM2151's writes with their frame and sample */
extern void (*s16_ym_log)(int a0, uint8_t value, int sample);
static FILE *ymlog;
static int ymlog_frame;
static void ym_log(int a0, uint8_t value, int sample)
{
    fprintf(ymlog, "%d %d %d %02x\n", ymlog_frame, sample, a0, value);
}
extern int s16_video_mask;

/* The machine's data is kept until the end: no leak reports for it. */
const char *__asan_default_options(void)
{
    return "detect_leaks=0";
}

/* --- stdio implementation of s16_io_t --------------------------------------- */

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

static int host_read_at(void *ctx, void *f, uint32_t ofs, void *buf, uint32_t len)
{
    (void)ctx;
    if (fseek((FILE *)f, ofs, SEEK_SET) != 0)
        return -1;
    return (int)fread(buf, 1, len, (FILE *)f);
}

static void host_close(void *ctx, void *f)
{
    (void)ctx;
    fclose((FILE *)f);
}

/* The loader's scratch memory, counted. */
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

static const s16_io_t io = {NULL,         host_list_dir, host_open,     host_size,
                           host_read_at, host_close,    scratch_alloc, scratch_free};

/* The machine's data: PSRAM on the board, counted. */
static uint32_t data_total;
static void *host_alloc(uint32_t size)
{
    data_total += size;
    return malloc(size);
}

/* The board's SRAM for what the core keeps there. */
static void *fast_alloc(uint32_t size)
{
    return malloc(size);
}

/* --- output helpers ------------------------------------------------------ */

/* RGB555; bit 15 marks a shadowed pixel (s16_video.c), not a colour */
static uint32_t rgb555(uint16_t p)
{
    return (uint32_t)(((p >> 10) & 0x1f) * 255 / 31) << 16 | (uint32_t)(((p >> 5) & 0x1f) * 255 / 31) << 8 |
           (uint32_t)((p & 0x1f) * 255 / 31);
}

static void to_rgb32(const uint16_t *fb, uint32_t *out)
{
    for (int i = 0; i < canvas_w * canvas_h; i++)
        out[i] = rgb555(fb[i]);
}

static void put_rgb(FILE *f, const uint16_t *fb)
{
    static uint32_t px[MAX_PIXELS];
    static uint8_t rgb[MAX_PIXELS * 3];
    to_rgb32(fb, px);
    for (int i = 0; i < canvas_w * canvas_h; i++)
    {
        rgb[3 * i] = (uint8_t)(px[i] >> 16);
        rgb[3 * i + 1] = (uint8_t)(px[i] >> 8);
        rgb[3 * i + 2] = (uint8_t)px[i];
    }
    fwrite(rgb, 3, canvas_w * canvas_h, f);
}

static void dump_frame(const char *outdir, int frame, const uint16_t *fb)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/frame_%05d.ppm", outdir, frame);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", canvas_w, canvas_h);
    put_rgb(f, fb);
    fclose(f);
}

static void put16(FILE *f, uint16_t v)
{
    fputc(v & 0xff, f);
    fputc(v >> 8, f);
}

static void put32(FILE *f, uint32_t v)
{
    put16(f, v & 0xffff);
    put16(f, v >> 16);
}

static void wav_header(FILE *f, uint32_t samples)
{
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f);
    put32(f, 36 + samples * 4);
    fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16);
    put16(f, 1);
    put16(f, 2);
    put32(f, SAMPLERATE);
    put32(f, SAMPLERATE * 4);
    put16(f, 4);
    put16(f, 16);
    fwrite("data", 1, 4, f);
    put32(f, samples * 4);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int set_by_name(const char *s)
{
    for (int i = 0; i < S16_SET_COUNT; i++)
        if (!strcasecmp(s, s16_sets[i].folder) || !strcasecmp(s, s16_sets[i].mameset))
            return i;
    return -1;
}

/* --store: the flash, memory */
static void store_erase(void *ctx, uint32_t ofs, uint32_t len)
{
    memset((uint8_t *)ctx + ofs, 0xff, len);
}

static void store_program(void *ctx, uint32_t ofs, const uint8_t *data, uint32_t len)
{
    memcpy((uint8_t *)ctx + ofs, data, len);
}

/* --- main ---------------------------------------------------------------- */

int main(int argc, char **argv)
{
    /* the positional arguments come before the options */
    const char *pos[5] = {NULL};
    int npos = 0, a = 1;
    for (; a < argc && argv[a][0] != '-'; a++)
    {
        if (npos == 5)
        {
            fprintf(stderr, "unexpected argument %s\n", argv[a]);
            return 1;
        }
        pos[npos++] = argv[a];
    }
    /* the set is optional: a number there is the frame count */
    if (npos >= 2 && isdigit((unsigned char)pos[1][0]) && set_by_name(pos[1]) < 0)
    {
        for (int i = npos; i > 1; i--)
            pos[i] = pos[i - 1];
        pos[1] = NULL;
        npos++;
    }
    int coin_at = -1, start_at = -1, play_at = -1, live = 0, scale = 0, mute = 0;
    int variant = -1, trace_at = -1, dumpram_at = -1, profile_from = 0, switch_at = -1;
    int hold_from = -1, hold_to = -1;
    uint32_t hold_bits = 0;
    int dsw[S16_DIP_PORTS] = {-1, -1};
    const char *profile_path = NULL;
    const char *video_path = NULL, *wav_path = NULL, *hash_path = NULL;
    int use_store = 0; /* --store */
    int key_at[MAX_KEYS], nkeys = 0;
    uint32_t key_mask[MAX_KEYS];
    for (; a < argc; a++)
    {
        if (!strcmp(argv[a], "--live"))
            live = 1;
        else if (!strcmp(argv[a], "--scale") && a + 1 < argc)
            scale = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--mute"))
            mute = 1;
        else if (!strcmp(argv[a], "--variant") && a + 1 < argc)
            variant = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--wav") && a + 1 < argc)
            wav_path = argv[++a];
        else if (!strcmp(argv[a], "--coin") && a + 1 < argc)
            coin_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--start") && a + 1 < argc)
            start_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--play") && a + 1 < argc)
            play_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--video") && a + 1 < argc)
            video_path = argv[++a];
        else if (!strncmp(argv[a], "--dsw", 5) && argv[a][5] >= '1' && argv[a][5] <= '2' && !argv[a][6] &&
                 a + 1 < argc)
        {
            const int port = argv[a][5] - '1';
            dsw[port] = (int)strtol(argv[++a], NULL, 0);
        }
        else if (!strcmp(argv[a], "--hold") && a + 3 < argc)
        {
            hold_bits = (uint32_t)strtoul(argv[++a], NULL, 16);
            hold_from = atoi(argv[++a]);
            hold_to = atoi(argv[++a]);
        }
        else if (!strcmp(argv[a], "--framelog") && a + 1 < argc)
        {
            framelog = fopen(argv[++a], "w");
            FILE *h = fopen("s16/musashi/hot_handlers.txt", "r");
            char line[128];
            while (h && fgets(line, sizeof(line), h))
            {
                line[strcspn(line, "\r\n")] = 0;
                for (int i = 0; i < S16_M68K_NHANDLERS; i++)
                    if (line[0] != '#' && !strcmp(line, s16_m68k_names[i]))
                        handler_hot[i] = 1;
            }
            if (h)
                fclose(h);
        }
        else if (!strcmp(argv[a], "--profile") && a + 1 < argc)
            profile_path = argv[++a];
        else if (!strcmp(argv[a], "--profile-from") && a + 1 < argc)
            profile_from = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--hash") && a + 1 < argc)
            hash_path = argv[++a];
        else if (!strcmp(argv[a], "--store"))
            use_store = 1;
        else if (!strcmp(argv[a], "--only") && a + 1 < argc)
        {
            a++;
            s16_snd_mask = !strcmp(argv[a], "ym") ? 1 : !strcmp(argv[a], "upd") ? 2 : 3;
        }
        else if (!strcmp(argv[a], "--master") && a + 1 < argc)
        {
            extern int s16_master_override;
            s16_master_override = atoi(argv[++a]);
        }
        else if (!strcmp(argv[a], "--sndref"))
        {
            extern int s16_snd_ref;
            s16_snd_ref = 1;
        }
        else if (!strcmp(argv[a], "--ymlog") && a + 1 < argc)
        {
            ymlog = fopen(argv[++a], "w");
            s16_ym_log = ym_log;
            extern void (*s16_upd_log)(int a0, uint8_t value, int sample);
            s16_upd_log = ym_log;
        }
        else if (!strcmp(argv[a], "--switch") && a + 1 < argc)
            switch_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--layers") && a + 1 < argc)
            s16_video_mask = (int)strtol(argv[++a], NULL, 0);
        else if (!strcmp(argv[a], "--trace") && a + 1 < argc)
            trace_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--dumpram") && a + 1 < argc)
            dumpram_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--keys") && a + 1 < argc && nkeys < MAX_KEYS)
        {
            if (sscanf(argv[++a], "%d:%x", &key_at[nkeys], &key_mask[nkeys]) == 2)
                nkeys++;
        }
        else
        {
            fprintf(stderr, "unknown option %s\n", argv[a]);
            return 1;
        }
    }
#if !HOST_SDL
    (void)scale;
    (void)mute;
    if (live)
    {
        fprintf(stderr,
                "%s: built without SDL2, so --live is not available.\n"
                "Install libsdl2-dev and rerun hosttest/build.sh.\n",
                argv[0]);
        return 1;
    }
#endif
    if (npos < (live ? 1 : 4))
    {
        fprintf(stderr,
                "usage: %s <romroot> [set] <frames> <dump-every-N> [outdir] [options]\n"
                "       %s <romroot> [set] [frames] [dump-every-N] [outdir] --live [options]\n",
                argv[0], argv[0]);
        return 1;
    }
    const char *romroot = pos[0];
    int set = pos[1] ? set_by_name(pos[1]) : -1;
    if (pos[1] && set < 0)
    {
        fprintf(stderr, "unknown set %s\n", pos[1]);
        return 1;
    }
    /* live: until the window is closed, frames dumped with F12 */
    const int frames = pos[2] ? atoi(pos[2]) : INT_MAX;
    const int every = pos[3] ? atoi(pos[3]) : 0;
    const char *outdir = pos[4] ? pos[4] : "hosttest/out";

    s16_init(S16_FMT_RGB555, SAMPLERATE);

    /* what is on the "card" */
    char dir[1024];
    s16_files_t found[S16_SET_COUNT];
    for (int s = 0; s < S16_SET_COUNT; s++)
    {
        const s16_set_info_t *si = &s16_sets[s];
        snprintf(dir, sizeof(dir), "%s/%s", romroot, si->folder);
        found[s] = s16_probe((s16_set_id_t)s, &io, dir);
        const int v = s16_variant_found((s16_set_id_t)s, found[s]);
        printf("%-17s %2d of %2d files: %s%s\n", si->title, __builtin_popcountll(found[s]), si->nfiles,
               v >= 0 ? "complete, " : "incomplete", v >= 0 ? si->variant_set[v] : "");
        for (int w = 0; w < si->nvariants; w++)
            if (s16_variant_found((s16_set_id_t)s, found[s] & s16_variant_files((s16_set_id_t)s, w)) == w)
                printf("  variant %d %-10s (%s) complete\n", w, si->variant_set[w], si->variant_name[w]);
        if (set < 0 && v >= 0)
            set = s;
    }
    if (set < 0)
    {
        fprintf(stderr, "no complete set under %s\n", romroot);
        return 2;
    }
    const s16_set_info_t *si0 = &s16_sets[set];
    const s16_set_info_t *si = si0;
    if (variant < 0)
        variant = s16_variant_found((s16_set_id_t)set, found[set]);
    if (variant < 0 || variant >= si->nvariants)
    {
        const int near = s16_variant_nearest((s16_set_id_t)set, found[set]);
        const s16_files_t missing = s16_variant_files((s16_set_id_t)set, near) & ~found[set];
        printf("%s is incomplete; for %s these are missing:\n", si->title, si->variant_set[near]);
        for (int i = 0; i < si->nfiles; i++)
            if (missing & ((s16_files_t)1 << i))
                printf("  %s (crc %08x)\n", si->files[i].name, si->files[i].crc);
        return 2;
    }

    snprintf(dir, sizeof(dir), "%s/%s", romroot, si->folder);
    const uint8_t *parts[S16_P_COUNT];
    uint32_t part_sizes[S16_P_COUNT];
    double t0 = now_s();
    const s16_files_t got = s16_load((s16_set_id_t)set, variant, &io, dir, host_alloc, free, parts, part_sizes);
    if (got != s16_variant_files((s16_set_id_t)set, variant))
    {
        printf("%s (%s): loading failed\n", si->title, si->variant_set[variant]);
        return 2;
    }
    const double t_load = now_s() - t0;
    if (use_store)
    {
        /* the same set copied by the flash store into a flash of its own, and
         * run from there: the board without PSRAM */
        uint8_t *flash = malloc(16u << 20);
        memset(flash, 0xff, 16u << 20);
        fs_flash_t fl;
        memset(&fl, 0, sizeof(fl));
        fl.base = flash;
        fl.room = 16u << 20;
        fl.ctx = flash;
        fl.erase = store_erase;
        fl.program = store_program;
        fs_work_t work;
        memset(&work, 0, sizeof(work));
        work.locs = malloc(sizeof(fs_locs_t));
        work.extra = malloc(S16_KEY_BYTES);
        fs_stream_slot(&work.stream, 0, malloc(FS_STREAM_DICT), malloc(FS_STREAM_STATE), malloc(FS_STREAM_CHUNK));
        fs_stream_slot(&work.stream, 1, malloc(FS_STREAM_DICT), malloc(FS_STREAM_STATE), malloc(FS_STREAM_CHUNK));
        uint8_t *window = malloc(0x10000);
        fs_set_t fset;
        s16_flash_ctx_t fctx;
        s16_flash_set(&fset, &fctx, (s16_set_id_t)set, variant, &io, dir);
        fset.work = &work;
        const int r = fs_write(&fl, &fset, window, 0x10000);
        if (r != FS_OK)
        {
            printf("%s (%s): the flash store's copy failed (%d)\n", si->title, si->variant_set[variant], r);
            return 2;
        }
        fs_parts(&fl, &fset, parts, part_sizes);
        printf("running from the flash store's copy (%u KB)\n", fs_need(&fset) / 1024);
    }
    t0 = now_s();
    rom_lo = parts[S16_P_MAIN];
    rom_hi = parts[S16_P_MAIN] + part_sizes[S16_P_MAIN];
    if (!s16_start((s16_set_id_t)set, variant, parts, part_sizes, fast_alloc, host_alloc))
    {
        printf("start failed\n");
        return 2;
    }
    uint8_t dips[S16_DIP_PORTS];
    s16_dip_defaults((s16_set_id_t)set, variant, dips);
    for (int p = 0; p < S16_DIP_PORTS; p++)
        if (dsw[p] >= 0)
            dips[p] = (uint8_t)dsw[p];
    s16_set_dips(dips);
    printf("%s (%s, %s): loaded in %.0f ms (%u KB of data), started in %.1f ms; %u bytes kept in SRAM\n",
           si->title, si->variant_set[variant], si->variant_name[variant], t_load * 1000, data_total / 1024,
           (now_s() - t0) * 1000, s16_fast_bytes());
    printf("ROM loader: at most %u bytes of scratch memory\n", scratch_peak);

    mkdir(outdir, 0755);

    FILE *wav = NULL;
    if (wav_path)
    {
        wav = fopen(wav_path, "wb");
        if (wav)
            wav_header(wav, 0);
    }
    FILE *video = video_path ? fopen(video_path, "wb") : NULL;
    FILE *hash = hash_path ? fopen(hash_path, "w") : NULL;

    static uint16_t fb[MAX_PIXELS];
    int16_t audio[2 * SAMPLES_PER_FRAME];
    uint32_t total_samples = 0;
    double t_emu = 0, t_snd = 0, t_render = 0, t_emu_max = 0, t_snd_max = 0, t_render_max = 0;
    int peak = 0;

#if HOST_SDL
    static uint32_t px[MAX_PIXELS];
    if (live)
    {
        if (!hsdl_init(canvas_w, canvas_h, 0, scale ? scale : 3, !mute, 16667))
            return 1;
    }
#endif

    s16_pads_t pads;
    s16_pads_reset(&pads);
    pads.wait_release = 0;
    pads.xy_b3 = 1;
    pads.jump_b3 = set == S16_SET_ALTBEAST;
    profiling = profile_path != NULL && profile_from == 0;
    uint32_t pad = 0; /* live: the keyboard */
    int quit = 0;
    int max_events = 0; /* the most events in a frame (S16_MAX_EVENTS) */
    for (int f = 0; f < frames && !quit; f++)
    {
        int settings = 0, fps = 0;
        uint32_t in = s16_pads_map(&pads, pad, 0, s16_pads_roles(pad, 0), 0, 0, &settings, &fps);
        if (settings)
        {
            printf("frame %d: SELECT+START: reset\n", f);
            s16_reset();
            s16_sound_reset();
            s16_pads_reset(&pads);
        }
        if (coin_at >= 0 && f >= coin_at && f < coin_at + 6)
            in |= S16_IN_COIN1;
        if (start_at >= 0 && f >= start_at && f < start_at + 6)
            in |= S16_IN_START1;
        for (int k = 0; k < nkeys; k++)
            if (f >= key_at[k] && f < key_at[k] + 6)
                in |= key_mask[k];
        if (play_at >= 0 && f >= play_at)
        {
            /* mostly right, as the rounds go; attack often, jump now and then */
            static const uint32_t dirs[8] = {S16_IN_RIGHT, S16_IN_RIGHT, S16_IN_RIGHT | S16_IN_UP, S16_IN_RIGHT,
                                             S16_IN_LEFT,  S16_IN_DOWN,  S16_IN_RIGHT,            S16_IN_UP};
            const int p = f - play_at;
            if ((p & 7) < 3)
                in |= S16_IN_B1;
            if ((p % 90) < 6)
                in |= S16_IN_B2;
            in |= dirs[(p / 40) & 7];
        }
        /* --hold: these input bits (S16_IN_*), in place of the play's, from
         * one frame to another */
        if (hold_from >= 0 && f >= hold_from && f < hold_to)
            in = (in & ~0xffffu) | hold_bits;

        if (profile_path && f == profile_from)
            profiling = 1;
        if (f == switch_at)
        {
            int other = (set + 1) % S16_SET_COUNT;
            while (other != set && s16_variant_found((s16_set_id_t)other, found[other]) < 0)
                other = (other + 1) % S16_SET_COUNT;
            const int ov = s16_variant_found((s16_set_id_t)other, found[other]);
            if (ov < 0)
            {
                printf("--switch: the other set is not complete\n");
                return 2;
            }
            for (int p = 0; p < S16_P_COUNT; p++)
                if (parts[p])
                    free((void *)parts[p]);
            snprintf(dir, sizeof(dir), "%s/%s", romroot, s16_sets[other].folder);
            if (s16_load((s16_set_id_t)other, ov, &io, dir, host_alloc, free, parts, part_sizes) !=
                    s16_variant_files((s16_set_id_t)other, ov) ||
                !s16_start((s16_set_id_t)other, ov, parts, part_sizes, fast_alloc, host_alloc))
            {
                printf("--switch: loading %s failed\n", s16_sets[other].title);
                return 2;
            }
            s16_sound_reset();
            set = other;
            si = &s16_sets[set];
            pads.jump_b3 = set == S16_SET_ALTBEAST;
            printf("frame %d: switched to %s (%s)\n", f, si->title, si->variant_set[ov]);
        }
        double ta = now_s();
        frame_insns = frame_cold = frame_coldh = 0;
        s16_run_frame(in);
        if (framelog)
            fprintf(framelog, "%d %u %u %u\n", f, frame_insns, frame_cold, frame_coldh);
        double tb = now_s();
        const s16_event_t *ev;
        const int nev = s16_take_events(&ev);
        if (nev > max_events)
            max_events = nev;
        ymlog_frame = f;
        s16_sound_frame(ev, nev, audio, SAMPLES_PER_FRAME);
        double tc = now_s();
        s16_render_begin();
        for (int y = 0; y < S16_H; y += 16) /* in bands, as the board draws */
            s16_render_rows(fb + (y + (CANVAS_H - S16_H) / 2) * CANVAS_W, CANVAS_W, y, y + 16);
        double td = now_s();
        t_emu += tb - ta;
        t_snd += tc - tb;
        t_render += td - tc;
        if (tb - ta > t_emu_max)
            t_emu_max = tb - ta;
        if (tc - tb > t_snd_max)
            t_snd_max = tc - tb;
        if (td - tc > t_render_max)
            t_render_max = td - tc;

        for (int i = 0; i < 2 * SAMPLES_PER_FRAME; i++)
        {
            int v = audio[i] < 0 ? -audio[i] : audio[i];
            if (v > peak)
                peak = v;
        }
        if (wav)
        {
            fwrite(audio, sizeof(int16_t), 2 * SAMPLES_PER_FRAME, wav);
            total_samples += SAMPLES_PER_FRAME;
        }
        if (video)
            put_rgb(video, fb);
        if (every > 0 && (f % every) == 0)
            dump_frame(outdir, f, fb);

#if HOST_SDL
        if (live)
        {
            to_rgb32(fb, px);
            hsdl_present(px);
            for (;;)
            {
                int evs = 0;
                pad = hsdl_poll(&evs);
                if (evs & HSDL_EV_DUMP)
                {
                    dump_frame(outdir, f, fb);
                    printf("LIVE: frame %d dumped to %s/frame_%05d.ppm\n", f, outdir, f);
                }
                if (evs & HSDL_EV_QUIT)
                {
                    quit = 1;
                    break;
                }
                hsdl_status(si->title, f);
                if (!hsdl_paused() || (evs & HSDL_EV_STEP))
                    break;
                hsdl_idle();
            }
            if (!quit)
            {
                hsdl_audio(audio, SAMPLES_PER_FRAME);
                hsdl_pace();
            }
        }
#endif
        if (hash)
        {
            uint32_t c = (uint32_t)mz_crc32(MZ_CRC32_INIT, (const uint8_t *)m.workram, sizeof(m.workram));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.tileram, sizeof(m.tileram));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.textram, sizeof(m.textram));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.sprram, sizeof(m.sprram));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.palram, sizeof(m.palram));
            fprintf(hash, "%d %08x %04x\n", f, c, s16_stats()->main_pc);
        }
        if (f == dumpram_at)
        {
            static const struct
            {
                const char *name;
                const void *p;
                size_t n;
            } dumps[] = {{"workram", m.workram, sizeof(m.workram)},
                         {"tileram", m.tileram, sizeof(m.tileram)},
                         {"textram", m.textram, sizeof(m.textram)},
                         {"sprram", m.sprram, sizeof(m.sprram)},
                         {"palette", m.palram, sizeof(m.palram)},
                         {"mapper", m.mapper, sizeof(m.mapper)}};
            for (size_t i = 0; i < sizeof(dumps) / sizeof(dumps[0]); i++)
            {
                char path[1100];
                snprintf(path, sizeof(path), "%s/ram_%d_%s.bin", outdir, f, dumps[i].name);
                FILE *df = fopen(path, "wb");
                if (df)
                {
                    fwrite(dumps[i].p, 1, dumps[i].n, df);
                    fclose(df);
                }
            }
            printf("frame %d: RAM dumped to %s/ram_%d_*.bin\n", f, outdir, f);
        }
        if (trace_at >= 0 && f >= trace_at && f < trace_at + 60)
        {
            const s16_stats_t *st = s16_stats();
            printf("trace frame %d: main pc %06x, sound pc %04x, mcu pc %04x, display %d, remaps %u, mapper", f,
                   st->main_pc, st->sound_pc, st->mcu_pc, m.display_enable, st->remaps);
            for (int k = 0x10; k < 0x20; k++)
                printf(" %02x", m.mapper[k]);
            printf("\n");
        }
        if ((f + 1) % 60 == 0)
        {
            const s16_stats_t *st = s16_stats();
            printf("frame %5d  cpu %.2f ms (max %.2f)  sound %.2f (max %.2f)  render %.2f (max %.2f)  peak %5d  "
                   "pc %06x/%04x/%04x  latch %u irq %u/%u/%u  sprites %u  keyon %u upd %u  remaps %u  events max %u  "
                   "spins %u/%u\n",
                   f + 1, t_emu * 1000 / 60, t_emu_max * 1000, t_snd * 1000 / 60, t_snd_max * 1000,
                   t_render * 1000 / 60, t_render_max * 1000, peak, st->main_pc, st->sound_pc, st->mcu_pc,
                   st->latch_writes, st->main_irqs, st->sound_irqs, st->mcu_irqs, st->sprites_drawn, st->ym_keyons,
                   st->upd_bytes, st->remaps, st->max_events, st->m68k_spins, st->z80_spins);
#if S16_FRAME_STATS
            printf("  parts us a frame: cpu %u (8751 %u), sound %u (YM %u, others %u), draw %u (sprites %u)\n",
                   s16_prof[0] / 60000, s16_prof[7] / 60000, s16_prof[1] / 60000, s16_prof[2] / 60000,
                   s16_prof[3] / 60000, s16_prof[4] / 60000, s16_prof[6] / 60000);
            memset(s16_prof, 0, sizeof(s16_prof));
#endif
            t_emu = t_snd = t_render = t_emu_max = t_snd_max = t_render_max = 0;
            peak = 0;
        }
    }

    printf("most events in a frame: %d (room for %d)\n", max_events, S16_MAX_EVENTS);
    if (profile_path)
        write_profile(profile_path);
    if (wav)
    {
        wav_header(wav, total_samples);
        fclose(wav);
    }
    if (video)
        fclose(video);
    if (hash)
        fclose(hash);
#if HOST_SDL
    if (live)
        hsdl_quit();
#endif
    return 0;
}
