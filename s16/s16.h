/*
 * Sega System 16B, the emulated board, for the Frens family of RP2350
 * emulators.
 *
 * Plain C with no Pico dependencies: the same sources build for the board
 * and for the host harness in hosttest/. One set runs at a time.
 *
 * The board, after MAME's sega/segas16b.cpp with its devices
 * sega/315_5195.cpp (the memory mapper), segaic16.cpp (the tilemaps and the
 * palette), sega16sp.cpp (the sprites), segaic16_m.cpp (the 315-5248
 * multiplier and 315-5250 compare/timer) and fd1089.cpp (license
 * BSD-3-Clause, Aaron Giles; fd1089: Nicola Salmoria, Andreas Naive,
 * Charles MacDonald):
 *   - a 68000 at 10 MHz behind the 315-5195 memory mapper, which the game
 *     programs: where its ROM, RAM, video RAM and I/O sit in the address
 *     space;
 *   - on some sets an Intel 8751 MCU at 8 MHz, which reaches the 68000
 *     through the mapper (its interrupts, and reads and writes of its
 *     memory);
 *   - two scrolling tilemaps of 1024x512 (each four of 16 pages of 64x32
 *     tiles of 8x8, 3 bits a pixel), with row and column scroll and an
 *     alternate set per 8 rows, and a fixed text layer;
 *   - sprites of any width and height, zoomed, with shadows and four
 *     priorities against the tilemaps;
 *   - 2048 colours of 5 bits a component, each with a shadow or highlight
 *     colour;
 *   - a sound board fed by a latch: a Z80 at 5 MHz with a YM2151 and a
 *     uPD7759 the Z80 feeds a byte at a time.
 * The raster is 320x224 at 60.05 Hz.
 *
 * Speed. One frame of the board runs per frame of the display (60 Hz).
 *
 * Video. The picture is drawn in bands of rows into the canvas of the
 * framework (s16_render_rows), from the machine's RAM as it is, right after
 * a frame (s16_run_frame), which ends at the start of vblank.
 *
 * Sound. The main CPU only ever reaches the sound board through the latch
 * and its interrupt, so the sound board runs a frame after the main CPU,
 * from the frame's list of timestamped writes (s16_sound.c). On the board
 * that is on core1.
 */
#ifndef S16_CORE_H
#define S16_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The picture. */
#define S16_W 320
#define S16_H 224

/* The games. */
typedef enum
{
    S16_SET_GOLDNAXE = 0,
    S16_SET_AURAIL,
    S16_SET_ALTBEAST,
    S16_SET_WB3,
    S16_SET_DDUX,
    S16_SET_SDI,
    S16_SET_COUNT
} s16_set_id_t;

/* Pixel format of the canvas: RGB555 (bit 15 is used by the renderer). */
typedef enum
{
    S16_FMT_RGB555 = 0
} s16_fmt_t;

/* Inputs, active high: player 1 in bits 0..6, player 2 the same in bits
 * 8..14. */
#define S16_IN_LEFT 0x01
#define S16_IN_RIGHT 0x02
#define S16_IN_UP 0x04
#define S16_IN_DOWN 0x08
#define S16_IN_B1 0x10
#define S16_IN_B2 0x20
#define S16_IN_B3 0x40
#define S16_IN_P2(b) ((uint32_t)(b) << 8)
#define S16_IN_START1 0x10000u
#define S16_IN_START2 0x20000u
#define S16_IN_COIN1 0x40000u
#define S16_IN_COIN2 0x80000u
#define S16_IN_SERVICE 0x100000u

/* --- File access, implemented by the board (FatFs) and the host (stdio) --- */

typedef void (*s16_dir_cb)(void *arg, const char *name, uint32_t size, int is_dir);

typedef struct
{
    void *ctx;
    /* Calls cb for every entry of dir; returns 0 when dir cannot be opened. */
    int (*list_dir)(void *ctx, const char *dir, s16_dir_cb cb, void *arg);
    void *(*open)(void *ctx, const char *path);
    uint32_t (*size)(void *ctx, void *file);
    /* Returns the number of bytes read, or -1. */
    int (*read_at)(void *ctx, void *file, uint32_t offset, void *buf, uint32_t len);
    void (*close)(void *ctx, void *file);
    /* The loader's scratch memory, all freed before it returns: the list of a
     * folder's files, a 4 KB read buffer and the inflate state (about 8 KB).
     * NULL for malloc and free. */
    void *(*alloc)(void *ctx, uint32_t size);
    void (*free)(void *ctx, void *p);
} s16_io_t;

/* --- The ROM sets ----------------------------------------------------------- */

/* The regions the files are loaded into. MAME loads the 68000's program and
 * the sprites a byte from each of two files in turn (ROM_LOAD16_BYTE): each
 * such lane of bytes is a region of its own, put together by s16_load. */
typedef enum
{
    S16_R_MAIN_EVEN = 0, /* the 68000's program, the bytes at even addresses */
    S16_R_MAIN_ODD,
    S16_R_TILES,        /* three bit planes, one after the other */
    S16_R_SPRITES_EVEN, /* the sprites, the high bytes of their words */
    S16_R_SPRITES_ODD,
    S16_R_SOUND, /* the Z80's program at 0, the uPD7759's data from 0x10000 */
    S16_R_MCU,   /* the 8751's program */
    S16_R_KEY,   /* an FD1089's key (8 KB) */
    S16_R_COUNT
} s16_region_t;

typedef struct
{
    const char *name; /* MAME's name, for messages */
    uint32_t crc;
    uint32_t size;
    uint8_t region; /* s16_region_t */
    uint32_t offset; /* in the region */
    /* MAME's ROM_CONTINUE: the second half of the file goes to this offset
     * of the region (0: none) */
    uint32_t cont;
    /* 0: every variant of the set needs the file; else the variants (bit v)
     * whose own file it is */
    uint16_t variants;
} s16_romfile_t;

#define S16_MAX_VARIANTS 8

/* The ROM boards (MAME's segas16b_rom_board): where the ROMs sit and how the
 * tiles and the uPD7759's data are banked. */
typedef enum
{
    S16_ROMBOARD_5358_SMALL = 0,
    S16_ROMBOARD_5358,
    S16_ROMBOARD_5521,
    S16_ROMBOARD_5704,
    S16_ROMBOARD_5797
} s16_romboard_t;

/* The DIP switches, as rows of a menu. */
typedef enum
{
    S16_DIP_DSW1 = 0, /* the coinage */
    S16_DIP_DSW2,     /* the game's own */
    S16_DIP_PORTS
} s16_dip_port_t;

typedef struct
{
    const char *label;        /* "Lives" */
    const char *help;         /* at most 40 characters */
    uint8_t port;             /* s16_dip_port_t */
    uint8_t mask;             /* its bits in that port */
    uint8_t count;            /* its choices */
    const char *const *names; /* what each choice is shown as */
    const uint8_t *values;    /* the bits of each choice */
} s16_dip_t;

typedef struct
{
    const char *title;   /* "Golden Axe" */
    const char *folder;  /* below /roms/arcade: "GOLDNAXE" */
    const char *mameset; /* "goldnaxe": the zip the set is usually found in */
    /* The variants in order of preference: MAME's set names, what is shown
     * for each, and their boards. */
    const char *variant_set[S16_MAX_VARIANTS];
    const char *variant_name[S16_MAX_VARIANTS];
    uint8_t variant_board[S16_MAX_VARIANTS]; /* s16_romboard_t */
    /* 0: no MCU; 1: the 8751 runs (its program is in the set); 2: MAME's
     * stand-in for an 8751 never dumped (wb3_i8751_sim: at vblank, IRQ 4
     * and the sound command from work RAM) */
    uint8_t variant_mcu[S16_MAX_VARIANTS];
    uint8_t variant_cpu[S16_MAX_VARIANTS]; /* 0: a plain 68000; an s16_fd1089_t */
    uint8_t nvariants;
    const s16_romfile_t *files;
    uint8_t nfiles;
    uint32_t region_size[S16_R_COUNT];
    /* the sizes per variant where they differ (MAME's regions of each set),
     * NULL when region_size is every variant's */
    const uint32_t (*variant_region_size)[S16_R_COUNT];
    uint32_t workram_size; /* 16 KB, or 256 KB */
    const s16_dip_t *dips;
    uint8_t ndips;
    uint8_t dsw[S16_DIP_PORTS]; /* MAME's defaults */
    uint16_t master_q8;         /* the mix's level in Q8, 0: the common one */
} s16_set_info_t;

extern const s16_set_info_t s16_sets[S16_SET_COUNT];

/* a variant's size of a region (s16_r_t) */
uint32_t s16_region_size(s16_set_id_t set, int variant, int region);

/* The switches a menu offers for a variant, and how many. */
const s16_dip_t *s16_variant_dips(s16_set_id_t set, int variant, int *count);

/* The ports (S16_DIP_PORTS bytes) a variant starts with: MAME's defaults. */
void s16_dip_defaults(s16_set_id_t set, int variant, uint8_t *ports);

/* The choice these ports hold for a switch, or -1 if they hold none of them. */
int s16_dip_choice(const s16_dip_t *d, const uint8_t *ports);

/* Puts a choice of a switch into the ports. */
void s16_dip_select(const s16_dip_t *d, uint8_t *ports, int choice);

/* A mask of a set's files: bit i = files[i]. */
typedef uint64_t s16_files_t;

/* The files of the set's variant v. */
s16_files_t s16_variant_files(s16_set_id_t set, int v);

/* The first variant (in order of preference) whose files are all in found, or
 * -1. */
int s16_variant_found(s16_set_id_t set, s16_files_t found);

/* The variant closest to complete: for listing the missing files. */
int s16_variant_nearest(s16_set_id_t set, s16_files_t found);

/* The mask of the set's files present in dir (and dir/<mameset>, and
 * dir/<variant set> for an unzipped merged set), from the zip directories and
 * the CRCs of loose files, without loading anything. */
s16_files_t s16_probe(s16_set_id_t set, const s16_io_t *io, const char *dir);

/* The ROM loader: loads the files in `want` from dir, each to dest(arg, i)
 * (i = its index in the set's files), which may return NULL to skip one.
 * Returns the mask of the wanted files found. */
s16_files_t s16_load_files(s16_set_id_t set, s16_files_t want, const s16_io_t *io, const char *dir,
                           uint8_t *(*dest)(void *arg, int i), void *arg);

/* --- Reading files again, a piece at a time (the flash store) ---------------
 * Where each file of a set is, found once by s16_locate, so that a file can
 * be streamed many times without a scan of the folders. */
#define S16_LOC_POOL 4096 /* the paths, each once */
typedef struct
{
    int16_t path;       /* its path in the pool, -1: not found */
    uint8_t loose;      /* 1: a file of its own, 0: a zip entry */
    uint8_t method;     /* a zip entry's: 0 stored, 8 deflated */
    uint32_t lfh_ofs;   /* a zip entry's local header */
    uint32_t comp_size; /* a zip entry's compressed size */
} s16_loc_t;

typedef struct
{
    s16_loc_t file[64];
    uint16_t pool_used;
    char pool[S16_LOC_POOL];
} s16_locs_t;

/* Finds the files in `want` as s16_probe does and notes where each is.
 * Returns the mask of the wanted files found. */
s16_files_t s16_locate(s16_set_id_t set, s16_files_t want, const s16_io_t *io, const char *dir, s16_locs_t *locs);

/* The buffers of a stream, the caller's (no allocation): the inflate window
 * (32 KB), the inflate state and the read buffer. */
#define S16_STREAM_DICT 32768
#define S16_STREAM_STATE 8448 /* at least sizeof(tinfl_decompressor) (romload.c checks) */
#define S16_STREAM_CHUNK 4096
typedef struct
{
    uint8_t *dict;  /* S16_STREAM_DICT bytes */
    void *state;    /* S16_STREAM_STATE bytes, 8-byte aligned */
    uint8_t *chunk; /* S16_STREAM_CHUNK bytes */
    uint64_t bytes; /* the bytes handed out so far (a statistic) */
} s16_stream_t;

/* Bytes ofs..ofs+n-1 of file i, in order. */
typedef void (*s16_put_fn)(void *arg, int i, uint32_t ofs, const uint8_t *s, uint32_t n);

/* Streams the first `until` bytes of file i of the set to put, from where
 * s16_locate found it; when until is the file's size, all of it, its CRC
 * checked. Returns 1 when done. */
int s16_stream_file(s16_set_id_t set, int i, const s16_io_t *io, const s16_locs_t *locs, s16_stream_t *st,
                    uint32_t until, s16_put_fn put, void *arg);

/* --- The machine's data ---------------------------------------------------
 * What the machine runs from, built from the ROMs in memory from alloc (PSRAM
 * on the board). */
typedef enum
{
    S16_P_MAIN = 0, /* the 68000's program, 16-bit words in the host's order */
    S16_P_TILES,    /* tiles of 8x8, 4 bits a pixel, 32 bytes each */
    S16_P_SPRITES,  /* 16-bit words in the host's order, 4 pixels each */
    S16_P_SOUND,    /* MAME's soundcpu region */
    S16_P_MCU,      /* the 8751's program (4 KB), when the variant has one */
    S16_P_OPCODES,  /* an FD1089 set's program decrypted as opcodes (S16_P_MAIN
                     * then holds it decrypted as data), as S16_P_MAIN */
    S16_P_COUNT
} s16_part_t;

/* Loads the set's variant v from dir into memory from alloc. Fills parts[]
 * (and their sizes) and returns the mask of files found; the parts are
 * complete only when the variant's files are all in it. */
s16_files_t s16_load(s16_set_id_t set, int v, const s16_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                     void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes);

/* Each part's size for the variant (0: the variant has none). */
void s16_part_sizes(s16_set_id_t set, int v, uint32_t *sizes);

/* The flash store's way: a window of a part, ofs..ofs+size-1, built in buf
 * from the files s16_locate found, the same bytes as s16_load makes. MAIN,
 * OPCODES and SPRITES take an even ofs and size, TILES multiples of 32 and
 * size * 7 / 4 bytes of buf (the planes' slices after the window). An FD1089
 * set's MAIN and OPCODES need its key (s16_load_key). Returns 1 when done. */
#define S16_KEY_BYTES 0x2000
int s16_load_window(s16_set_id_t set, int v, const s16_io_t *io, const s16_locs_t *locs, s16_stream_t *st,
                    const uint8_t *key, int part, uint32_t ofs, uint32_t size, uint8_t *buf);

/* An FD1089 set's key (S16_KEY_BYTES) into key. Returns 1 when done. */
int s16_load_key(s16_set_id_t set, int v, const s16_io_t *io, const s16_locs_t *locs, s16_stream_t *st,
                 uint8_t *key);

/* --- Life cycle ------------------------------------------------------------ */

/* Once, before anything else. */
void s16_init(s16_fmt_t fmt, int samplerate);

/* Memory the core keeps for good in SRAM, or NULL when it cannot be had. */
typedef void *(*s16_alloc_fn)(uint32_t size);

/* Starts the machine on the parts (which must stay where they are), with
 * `slow` (PSRAM on the board) for its large RAM. Returns 0 when the set is
 * not valid. */
int s16_start(s16_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
              s16_alloc_fn fast, s16_alloc_fn slow);

/* The machine's own memory (*bytes of it), for a buffer while no set runs
 * (the flash store's copy). It holds nothing then that is kept: clear it and
 * call s16_init again before a set is started. */
void *s16_idle_memory(uint32_t *bytes);

/* The running set, or -1. */
int s16_running(void);

/* Power-on reset. */
void s16_reset(void);

/* The DIP switches (S16_DIP_PORTS bytes), seen the next time the game reads
 * them. s16_start sets the defaults. */
void s16_set_dips(const uint8_t *ports);

/* --- Running --------------------------------------------------------------- */

/* The 68000's cycles in a frame: 10 MHz over 262 lines of 400 pixels at
 * 6.2937 MHz (60.05 Hz). */
#define S16_MAIN_PER_FRAME 166528

/* Runs a frame of the 68000 (and the 8751) with these inputs (S16_IN_*):
 * from the start of vblank to the start of the next. */
void s16_run_frame(uint32_t inputs);

/* Something the main CPU did to the sound board, at its cycle in the frame. */
typedef struct
{
    uint32_t cycle;
    uint8_t kind; /* S16_EV_* */
    uint8_t value;
} s16_event_t;

#define S16_EV_LATCH 0 /* the sound latch written: its interrupt raised */
#define S16_MAX_EVENTS 64

/* The events of the frame just run; they stay valid until the next
 * s16_run_frame. */
int s16_take_events(const s16_event_t **events);

/* The sound board: a frame from those events, n stereo samples (left and
 * right interleaved) at the rate given to s16_init. */
void s16_sound_frame(const s16_event_t *events, int nevents, int16_t *audio, int n);

/* The sound board's own reset (with s16_reset when it runs elsewhere). */
void s16_sound_reset(void);

/* --- Video ------------------------------------------------------------------ */

/* Once per frame, before its bands: the sprite list and the colours. */
void s16_render_begin(void);

/* Draws rows y0..y1-1 of the picture; `fb` is the canvas pixel of the
 * picture's (0, y0), `stride` the canvas width in pixels. Bands go from the
 * top down. */
void s16_render_rows(uint16_t *fb, int stride, int y0, int y1);

/* --- Diagnostics ------------------------------------------------------------ */

typedef struct
{
    uint32_t main_pc, sound_pc, mcu_pc;
    uint32_t latch_writes;
    uint32_t max_events, events_dropped;
    uint32_t sprites_drawn;
    uint32_t palette_rebuilds;
    uint32_t main_irqs, sound_irqs, mcu_irqs;
    uint32_t mapper_writes, remaps;
    uint32_t ym_keyons, upd_bytes;
    uint32_t m68k_spins, z80_spins;
} s16_stats_t;

const s16_stats_t *s16_stats(void);

/* The core's SRAM use: the bytes from `fast` at the last s16_start. */
uint32_t s16_fast_bytes(void);

#ifdef __cplusplus
}
#endif

#endif
