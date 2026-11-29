/*
 * System 16B core internals: the machine state shared by the core's files.
 *
 * One machine runs at a time. `m` holds the 68000's side, the mapper, the
 * 8751 and the video; s16_sound.c keeps the sound board (which may run on
 * another core).
 */
#ifndef S16_INTERNAL_H
#define S16_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "s16.h"
#include "s16_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The board's timing: a 25.1748 MHz / 4 pixel clock, 400 x 262, 60.05 Hz;
 * the 68000 at 10 MHz, 635.6 cycles a line (S16_MAIN_PER_FRAME in s16.h).
 * Vblank is lines 224-261: a frame starts at line 224; the tilemaps latch
 * their scroll and page registers at line 261, 37 lines into it. */
#define S16_LINES 262
#define S16_LATCH_LINE 37
#define S16_LINE_CYCLES(n) ((uint32_t)(((uint64_t)(n) * S16_MAIN_PER_FRAME) / S16_LINES))

/* The sound CPU's cycles in a frame: 5 MHz over the same frame (83264).
 * A main CPU cycle is half a sound CPU cycle. */
#define S16_SOUND_PER_FRAME (S16_MAIN_PER_FRAME / 2)
#define S16_SOUND_PER_LINE 318

/* The 8751's machine cycles in a frame: 8 MHz / 12 (11102). The 68000 and
 * the 8751 run in turn in slices of 1/6000 s, MAME's quantum for them:
 * 1666 cycles of the 68000, 111 of the 8751. */
#define S16_MCU_PER_FRAME 11102
#define S16_MCU_SLICE 1666

/* One of the 315-5195's 8 regions after the game's programming, see s16.c */
typedef struct
{
    const uint16_t *ptr; /* words of the 64 KB page (with its mirroring), or NULL */
    uint32_t mask;       /* the page's address bits that reach ptr */
    uint8_t type;        /* S16_PG_* */
} s16_page_t;

typedef struct
{
    uint16_t *ptr;
    uint32_t mask;
    uint8_t type;
} s16_wpage_t;

/* what a page of the 68000's address space is */
enum
{
    S16_PG_MAPPER = 0, /* the 315-5195's registers (the low byte; nothing mapped) */
    S16_PG_ROM,        /* reads only; writes are ignored */
    S16_PG_RAM,        /* work RAM, tile RAM, text RAM, sprite RAM */
    S16_PG_PALETTE,
    S16_PG_IO,         /* the inputs and the video control */
    S16_PG_5704_BANK,  /* writes: the tile banks (171-5521/5704) */
    S16_PG_5797_MATH,  /* the 315-5248 multiplier, 315-5250 compare/timer, the tile banks */
    S16_PG_5797_CMP2,  /* the second compare/timer */
    S16_PG_NONE        /* nothing: writes ignored */
};

/* MAME's sega_315_5250_compare_timer_device, as far as these games use it */
typedef struct
{
    uint16_t regs[16];
    uint16_t counter;
    uint8_t bit;
} s16_cmptimer_t;

typedef struct
{
    int set; /* s16_set_id_t, or -1 */
    int variant;
    int romboard; /* s16_romboard_t */
    int has_mcu;
    int wb3_sim; /* MAME's wb3_i8751_sim in place of the 8751 */
    s16_fmt_t fmt;
    int samplerate;

    /* the data, see s16_part_t */
    const uint8_t *part[S16_P_COUNT];
    uint32_t part_size[S16_P_COUNT];

    /* the RAM, 16-bit words in the host's order */
    uint16_t workram[0x2000];  /* 16 KB */
    uint16_t tileram[0x8000];  /* 64 KB: 16 pages of 64x32 */
    uint16_t textram[0x800];   /* 4 KB: the text layer, then the tilemaps' registers */
    uint16_t palram[0x800];    /* 2048 colours */
    uint16_t sprram[0x400];    /* 128 sprites of 8 words */

    /* the 315-5195 */
    uint8_t mapper[0x20];
    uint8_t to_sound;

    /* the 171-5797's chips */
    uint16_t mult_regs[4];
    s16_cmptimer_t cmp[2];

    /* the video */
    uint8_t tile_bank[2];      /* tile banks of 4096 (banksize 0x1000) */
    uint8_t display_enable;
    uint8_t flip;
    uint16_t latched_page[4], latched_xscroll[4], latched_yscroll[4]; /* fg, bg, alternate fg, bg */
    uint8_t palette_dirty;

    uint8_t dsw[S16_DIP_PORTS];
    uint32_t inputs;
    /* SDI's trackballs (MAME's ANALOGX1, ANALOGY1, ANALOGX2, ANALOGY2):
     * 8-bit counts, moved by the d-pad while B is held */
    uint8_t trackball[4];

    s16_event_t events[S16_MAX_EVENTS];
    int nevents;

    s16_stats_t stats;
    uint32_t fast_bytes;
} s16_t;

extern s16_t m;

/* s16.c: the 68000's cycle of the frame now */
uint32_t s16_main_cycle_now(void);

/* s16_video.c */
void s16_video_init(void);
void s16_video_reset(void);
/* line 261: the tilemaps' scroll and page registers */
void s16_video_latch(void);
/* at the start: which tiles are empty */
void s16_video_scan_tiles(void);

/* s16_sound.c */
void s16_sound_start(void);

/* --- Profiling ---------------------------------------------------------------
 * In S16_FRAME_STATS builds: CPU cycles summed per part of the frame into
 * s16_prof[]: 0 the 68000 (7 the 8751 included), 1 the sound board (2 the
 * YM2151, 3 the uPD7759 included), 4 drawing (5 the tilemaps and 6 the
 * sprites included; of 5: 8 the foreground, 9 the background, 10 the text;
 * of 0: 11 the 68000's own runs, 12 the slow side of its bus).
 * The board provides s16_cycles() and prints the sums. */
#if S16_FRAME_STATS
#define S16_NPROF 13
extern uint32_t s16_prof[S16_NPROF];
uint32_t s16_cycles(void);
#define S16_PROF_START(t) const uint32_t t = s16_cycles()
#define S16_PROF_ADD(i, t) (s16_prof[i] += s16_cycles() - (t))
#else
#define S16_PROF_START(t) ((void)0)
#define S16_PROF_ADD(i, t) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif
