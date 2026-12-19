/*
 * Sega System 16B: the picture, after MAME's sega/segas16b_v.cpp,
 * sega/segaic16.cpp (the 16B tilemaps and the palette) and sega/sega16sp.cpp
 * (the 16B sprites) (license BSD-3-Clause, Aaron Giles), and MAME's
 * resistor networks (emu/video/resnet.cpp, BSD-3-Clause, Couriersud).
 *
 * The tilemaps: the foreground and the background each show 4 of the 16
 * pages of tile RAM (64x32 tiles of 8x8, a page select register of 4
 * nibbles: upper left, upper right, lower left, lower right) as a virtual
 * map of 1024x512, scrolled; per row of 8 pixels the row scroll table can
 * replace X or switch to the layer's alternate registers, and with column
 * scroll each column of 16 pixels has its own Y. The scroll and page
 * registers are latched at line 261 (s16_video_latch); the tables are read
 * as the picture is drawn. A tile word: b15 priority, b6-12 colour, b0-12
 * the code (b12 picks one of two tile banks of 4096). The text layer is
 * fixed, 40 columns of 28 rows: b15 priority, b9-11 colour, b0-8 the code.
 *
 * The sprites: a list of 128 of 8 words, ended by bit 15 of the third;
 * each is drawn row by row from a word address that steps by its pitch
 * (skipping a row where the vertical zoom carries), 4 pixels a word until a
 * pixel 15, with horizontal zoom. Pens 0 and 15 are transparent; a later
 * sprite covers an earlier one. Colour 63 is a shadow: the pixel under it
 * takes its colour's shadow or highlight (bit 15 of the colour).
 *
 * MAME's screen_update, per pixel: the background (opaque), the
 * foreground, the text, each marking a priority: background 1 (2 for a
 * priority tile), foreground 2 (4), text 4 (8). A sprite of priority p
 * shows where 1 << p is above the marks. Without the display enable, black.
 *
 * Drawn in bands of rows, from the top down, straight into the canvas's
 * colours: the row's sprites first (into a line of their own, with the span
 * they cover), then the tilemaps, marking their priorities only on a row
 * with sprites, then the sprites over the span they cover. A colour's 5-bit
 * components come out of MAME's resistor network unchanged, so a pixel's
 * shadow or highlight follows from the pixel itself: bit 15 of the canvas's
 * pixel (which the HSTX output ignores) holds the colour's bit 15, which
 * picks the highlight.
 */
#include <string.h>

#include "s16_internal.h"

/* The palette as RGB555, bit 15 the colour's own (highlight rather than
 * shadow). */
static uint16_t S16_RAM_DATA pal16[2048];

/* MAME's resistor weights: normal, shadow, highlight, per 5-bit value */
static uint8_t pal_normal[32], pal_shadow[32], pal_hilight[32];
/* a 5-bit component's shadow and highlight */
static uint8_t S16_RAM_DATA eff5[2][32];

/* a row in the making: the tilemaps' priorities and the sprites, with the
 * span the sprites cover */
static uint8_t S16_RAM_DATA row_pri[S16_W];
static uint16_t S16_RAM_DATA row_spr[S16_W];
static int spr_x0, spr_x1;
/* The columns the line's sprite rows cover, as merged spans, for the mix
 * (spr_x0..spr_x1 when there are more than S16_MAX_SPANS apart). */
#define S16_MAX_SPANS 16
static int16_t S16_RAM_DATA span_a[S16_MAX_SPANS], span_b[S16_MAX_SPANS];
static int nspans, spans_coarse;

static void S16_HOT(add_span)(int a, int b)
{
    if (a < spr_x0)
        spr_x0 = a;
    if (b > spr_x1)
        spr_x1 = b;
    if (spans_coarse)
        return;
    for (int i = 0; i < nspans; i++)
        if (a <= span_b[i] && b >= span_a[i])
        {
            if (a < span_a[i])
                span_a[i] = (int16_t)a;
            if (b > span_b[i])
                span_b[i] = (int16_t)b;
            return;
        }
    if (nspans == S16_MAX_SPANS)
    {
        spans_coarse = 1;
        return;
    }
    span_a[nspans] = (int16_t)a;
    span_b[nspans++] = (int16_t)b;
}
/* the text layer's rows (of 8 lines) with a tile to draw, from
 * s16_render_begin */
static uint32_t text_rows;
static void text_rows_scan(void);

/* The sprites of the frame, in list order, with where their drawing is. */
typedef struct
{
    const uint16_t *data; /* the bank */
    int16_t top, bottom;  /* screen lines [top, bottom) */
    int16_t xpos;         /* sprite space: 184 is the screen's column 0 */
    int8_t pitch;
    uint8_t flip;
    uint8_t vzoom, hzoom;
    uint16_t colpri;
    /* where the drawing is: the next row, its address before the step, the
     * vertical zoom's accumulator */
    int16_t y;
    uint16_t addr;
    uint8_t zacc;
} spr_t;

static spr_t S16_RAM_DATA spr[128];
static int nspr;

/* How the frame's sprites are drawn, the picture being the same: in the
 * list's order, or front to back, which leaves out what is hidden. That
 * order costs more a pixel, but is far quicker with many zoomed sprites on
 * top of each other, such as Altered Beast's clouds of smoke (14000 words
 * of them a frame). Chosen by the words the zoomed sprites take, about. */
#define FRONT_FIRST_WORDS 4000
static int front_first;
/* front to back: from this column to the right edge the line's sprites
 * cover everything */
static int spr_cov;

/* The host harness's choice of what is drawn (--layers): bit 0 the text,
 * 1 the foreground, 2 the background, 3 the sprites. */
int s16_video_mask = 15;

/* ---------------------------------------------------------------------------
 * The palette
 * ------------------------------------------------------------------------ */

/* MAME's compute_resistor_weights for one network of `n` resistors (0: none)
 * between 0 and 255, auto-scaled: the voltage of each resistor alone pulled
 * high, the others low. */
static void resistor_weights(const int *r, int n, double *w)
{
    double sum = 0;
    for (int i = 0; i < n; i++)
    {
        w[i] = 0;
        if (!r[i])
            continue;
        double g0 = 1e-12, g1 = 1e-12; /* the conductances to ground and to Vcc */
        for (int j = 0; j < n; j++)
        {
            if (!r[j])
                continue;
            if (j == i)
                g1 += 1.0 / r[j];
            else
                g0 += 1.0 / r[j];
        }
        const double r0 = 1.0 / g0, r1 = 1.0 / g1;
        w[i] = 255.0 * r0 / (r1 + r0);
        sum += w[i];
    }
    for (int i = 0; i < n; i++)
        w[i] *= 255.0 / sum;
}

static uint8_t combine(const double *w, int v, int b5)
{
    double s = 0;
    for (int i = 0; i < 5; i++)
        if (v & (1 << i))
            s += w[i];
    if (b5)
        s += w[5];
    int x = (int)(s + 0.5);
    return (uint8_t)(x > 255 ? 255 : x);
}

void s16_video_init(void)
{
    /* MAME's sega_16bit_common_base::palette_init */
    static const int res_normal[6] = {3900, 2000, 1000, 1000 / 2, 1000 / 4, 0};
    static const int res_sh[6] = {3900, 2000, 1000, 1000 / 2, 1000 / 4, 470};
    double wn[6], wsh[6];
    resistor_weights(res_normal, 6, wn);
    resistor_weights(res_sh, 6, wsh);
    for (int v = 0; v < 32; v++)
    {
        pal_normal[v] = combine(wn, v, 0);
        pal_shadow[v] = combine(wsh, v, 0);
        pal_hilight[v] = combine(wsh, v, 1);
    }
    /* the normal colours' 5-bit components are their values (pal_normal[v]
     * >> 3 == v): the effects by component */
    for (int v = 0; v < 32; v++)
    {
        eff5[0][pal_normal[v] >> 3] = (uint8_t)(pal_shadow[v] >> 3);
        eff5[1][pal_normal[v] >> 3] = (uint8_t)(pal_hilight[v] >> 3);
    }
    for (int x = 0; x < S16_W; x++)
        row_spr[x] = 0xffff;
    nspr = 0;
}

void s16_video_reset(void)
{
    nspr = 0;
    m.palette_dirty = 1;
}

static inline uint16_t rgb555(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
}

static void rebuild_palette(void)
{
    for (int i = 0; i < 2048; i++)
    {
        const uint16_t v = m.palram[i]; /* sBGR BBBB GGGG RRRR */
        const int r = ((v >> 12) & 0x01) | ((v << 1) & 0x1e);
        const int g = ((v >> 13) & 0x01) | ((v >> 3) & 0x1e);
        const int b = ((v >> 14) & 0x01) | ((v >> 7) & 0x1e);
        pal16[i] = (uint16_t)(rgb555(pal_normal[r], pal_normal[g], pal_normal[b]) | (v & 0x8000));
    }
    m.palette_dirty = 0;
    m.stats.palette_rebuilds++;
}

/* ---------------------------------------------------------------------------
 * The registers latched at line 261
 * ------------------------------------------------------------------------ */

void S16_HOT(s16_video_latch)(void)
{
    for (int i = 0; i < 4; i++)
    {
        m.latched_page[i] = m.textram[0xe80 / 2 + i];
        m.latched_yscroll[i] = m.textram[0xe90 / 2 + i];
        m.latched_xscroll[i] = m.textram[0xe98 / 2 + i];
    }
}

/* ---------------------------------------------------------------------------
 * The sprites' list
 * ------------------------------------------------------------------------ */

void S16_HOT(s16_render_begin)(void)
{
    if (m.set < 0)
        return;
    if (m.palette_dirty)
        rebuild_palette();
    const uint16_t *base = (const uint16_t *)m.part[S16_P_SPRITES];
    const uint32_t numbanks = m.part_size[S16_P_SPRITES] / 0x20000;
    nspr = 0;
    int zoomed = 0;
    for (int s = 0; s < 128; s++)
    {
        const uint16_t *d = &m.sprram[s * 8];
        if (d[2] & 0x8000)
            break; /* the end of the list */
        const int bottom = d[0] >> 8, top = d[0] & 0xff;
        int bank = (d[4] >> 8) & 0xf; /* MAME's default bank list */
        if (m.romboard == S16_ROMBOARD_5358 || m.romboard == S16_ROMBOARD_5358_SMALL)
        {
            static const uint8_t alternate[16] = {0, 255, 255, 255, 255, 255, 255, 3,
                                                  255, 255, 255, 2, 255, 1, 0, 255};
            bank = alternate[bank];
        }
        if ((d[2] & 0x4000) || top >= bottom || bank == 255 || !numbanks)
            continue;
        if (top >= S16_H)
            continue;
        bank %= (int)numbanks;
        spr_t *t = &spr[nspr++];
        t->data = base + 0x10000 * bank;
        t->top = (int16_t)top;
        t->bottom = (int16_t)bottom;
        t->xpos = (int16_t)(d[1] & 0x1ff);
        t->pitch = (int8_t)(d[2] & 0xff);
        t->flip = (d[2] & 0x100) ? 1 : 0;
        t->vzoom = (uint8_t)((d[5] >> 5) & 0x1f);
        t->hzoom = (uint8_t)(d[5] & 0x1f);
        t->colpri = (uint16_t)(((d[4] & 0xff) << 4) | (((d[1] >> 9) & 0xf) << 12));
        t->y = (int16_t)top;
        t->addr = d[3];
        t->zacc = 0;
        if (t->hzoom)
            zoomed += ((bottom < S16_H ? bottom : S16_H) - top) * (t->pitch < 0 ? -t->pitch : t->pitch);
    }
    front_first = zoomed >= FRONT_FIRST_WORDS;
    m.stats.sprites_drawn = (uint32_t)nspr;
    text_rows_scan();
}

/* One row of a sprite into row_spr: MAME's sega_sys16b_sprite_device::draw,
 * the row's address already stepped. */
static void S16_HOT(sprite_row)(const spr_t *t, uint16_t addr)
{
    const uint16_t *data = t->data;
    const int hzoom = t->hzoom;
    const uint16_t colpri = t->colpri;
    int xacc = 4 * hzoom;
    int x = t->xpos;
    const int xpos = t->xpos;
    uint16_t a = t->flip ? (uint16_t)(addr + 1) : (uint16_t)(addr - 1);
    if (hzoom == 0)
    {
        /* No horizontal zoom: every pixel is drawn, on the next column, so x
         * moves 4 a word and the 511-pixel limit below (checked at a word)
         * is never met; the row ends at a word whose last pixel is 15. The
         * span covered is set once, from where the row starts and ends. */
        const int flip = t->flip;
        for (;;)
        {
            const uint32_t w = flip ? data[--a] : data[++a];
            /* the 4 pixels in drawing order, the first in the top nibble */
            const uint32_t px = flip ? ((w & 0x000f) << 12) | ((w & 0x00f0) << 4) | ((w & 0x0f00) >> 4) | (w >> 12)
                                     : w;
            const unsigned sx = (unsigned)(x - 184);
            if (sx <= S16_W - 4)
            {
                uint16_t *o = &row_spr[sx];
#define S16_SPR(k)                                                                                                     \
    {                                                                                                                  \
        const uint32_t c = (px >> (12 - 4 * (k))) & 0xf;                                                                \
        if (c != 0 && c != 15)                                                                                         \
            o[k] = (uint16_t)(colpri | c);                                                                             \
    }
                S16_SPR(0); S16_SPR(1); S16_SPR(2); S16_SPR(3);
#undef S16_SPR
            }
            else
            {
                for (int k = 0; k < 4; k++)
                {
                    const uint32_t c = (px >> (12 - 4 * k)) & 0xf;
                    const unsigned kx = sx + (unsigned)k;
                    if (kx < S16_W && c != 0 && c != 15)
                        row_spr[kx] = (uint16_t)(colpri | c);
                }
            }
            x += 4;
            if ((px & 0xf) == 15)
                break;
        }
        int x0 = xpos - 184, x1 = x - 184;
        if (x0 < 0)
            x0 = 0;
        if (x1 > S16_W)
            x1 = S16_W;
        if (x0 < x1)
            add_span(x0, x1);
        return;
    }
    int lo = S16_W, hi = -1;
    for (;;)
    {
        if (((xpos - x) & 0x1ff) == 1)
            break;
        uint16_t pixels;
        int order;
        if (!t->flip)
        {
            pixels = data[++a];
            order = 12;
        }
        else
        {
            pixels = data[--a];
            order = 0;
        }
        int pix = 0;
        for (int k = 0; k < 4; k++)
        {
            const int sh = t->flip ? 4 * k : 12 - 4 * k;
            pix = (pixels >> sh) & 0xf;
            xacc = (xacc & 0x3f) + hzoom;
            if (xacc < 0x40)
            {
                const int sx = x - 184;
                if ((unsigned)sx < S16_W && pix != 0 && pix != 15)
                {
                    row_spr[sx] = (uint16_t)(colpri | pix);
                    if (sx < lo)
                        lo = sx;
                    if (sx > hi)
                        hi = sx;
                }
                x++;
            }
        }
        (void)order;
        if (pix == 15)
            break;
    }
    if (lo <= hi)
        add_span(lo, hi + 1);
}

/* The same for a frame drawn front to back: the sprites from the last of the
 * list, which covers the others, to the first, a pixel only where none is
 * yet, and no further than spr_cov. MAME's limit of 511 pixels a row lies
 * beyond the right edge. */
static void S16_HOT(sprite_row_front)(const spr_t *t, uint16_t addr)
{
    const uint16_t *data = t->data;
    const uint32_t hzoom = t->hzoom;
    const uint32_t colpri = t->colpri;
    const int flip = t->flip;
    const int cov = spr_cov;
    const int x0 = t->xpos - 184; /* screen column */
    uint32_t xacc = (4 * hzoom) & 0x3f;
    int x = x0;
    uint16_t a = flip ? (uint16_t)(addr + 1) : (uint16_t)(addr - 1);
    while (x < cov)
    {
        const uint32_t w = flip ? data[--a] : data[++a];
        /* the 4 pixels in drawing order, the first in the top nibble */
        const uint32_t px = flip ? ((w & 0x000f) << 12) | ((w & 0x00f0) << 4) | ((w & 0x0f00) >> 4) | (w >> 12) : w;
        if (xacc + 4 * hzoom < 0x40)
        {
            /* no pixel of the word is dropped by the zoom */
            xacc += 4 * hzoom;
            if (px != 0)
            {
                if ((unsigned)x <= S16_W - 4)
                {
                    uint16_t *o = &row_spr[x];
#define S16_SPR(k)                                                                                                     \
    {                                                                                                                  \
        const uint32_t c = (px >> (12 - 4 * (k))) & 0xf;                                                                \
        if (c != 0 && c != 15 && o[k] == 0xffff)                                                                       \
            o[k] = (uint16_t)(colpri | c);                                                                             \
    }
                    S16_SPR(0); S16_SPR(1); S16_SPR(2); S16_SPR(3);
#undef S16_SPR
                }
                else
                {
                    for (int k = 0; k < 4; k++)
                    {
                        const uint32_t c = (px >> (12 - 4 * k)) & 0xf;
                        const unsigned kx = (unsigned)(x + k);
                        if (kx < S16_W && c != 0 && c != 15 && row_spr[kx] == 0xffff)
                            row_spr[kx] = (uint16_t)(colpri | c);
                    }
                }
            }
            x += 4;
        }
        else
        {
            for (int sh = 12; sh >= 0; sh -= 4)
            {
                xacc += hzoom;
                if (xacc >= 0x40)
                {
                    xacc -= 0x40; /* dropped */
                    continue;
                }
                const uint32_t c = (px >> sh) & 0xf;
                if ((unsigned)x < S16_W && c != 0 && c != 15 && row_spr[x] == 0xffff)
                    row_spr[x] = (uint16_t)(colpri | c);
                x++;
            }
        }
        if ((px & 0xf) == 15)
            break;
    }
    const int xa = x0 < 0 ? 0 : x0, xb = x > S16_W ? S16_W : x;
    if (xa < xb)
    {
        add_span(xa, xb);
        int c = cov;
        while (c > 0 && row_spr[c - 1] != 0xffff)
            c--;
        spr_cov = c;
    }
}

/* The sprites' rows for screen line y, into row_spr (0xffff where none),
 * and the span they cover, [spr_x0, spr_x1): every sprite in the list
 * stepped to y (their rows above are passed, not drawn). */
static void S16_HOT(sprites_line)(int y)
{
    spr_x0 = S16_W;
    spr_x1 = 0;
    nspans = 0;
    spans_coarse = 0;
    spr_cov = S16_W;
    const int front = front_first;
    for (int n = 0; n < nspr; n++)
    {
        spr_t *t = &spr[front ? nspr - 1 - n : n];
        if (y < t->top || y >= t->bottom)
            continue;
        while (t->y <= y)
        {
            /* advance a row; the vertical zoom's carry skips one more */
            t->addr = (uint16_t)(t->addr + t->pitch);
            t->zacc = (uint8_t)(t->zacc + t->vzoom);
            if (t->zacc & 0x20)
            {
                t->addr = (uint16_t)(t->addr + t->pitch);
                t->zacc &= 0x1f;
            }
            if (t->y == y)
            {
                if (front)
                    sprite_row_front(t, t->addr);
                else
                    sprite_row(t, t->addr);
            }
            t->y++;
        }
    }
}

/* ---------------------------------------------------------------------------
 * The tilemaps
 * ------------------------------------------------------------------------ */

#if S16_TILE_SRAM_TEST
/* measuring: 128 tiles in SRAM stand for all (a wrong picture), to see what
 * the reads from PSRAM cost */
static uint32_t S16_RAM_DATA test_tiles[128 * 8];
#define TILE_GFX ((const uint32_t *)test_tiles)
#define TILE_MASK 127u
#else
#define TILE_GFX ((const uint32_t *)m.part[S16_P_TILES])
#define TILE_MASK (m.part_size[S16_P_TILES] / 32 - 1)
#endif

/* A bit per tile, set when it has no pixel (pen 0 on all its rows): such a
 * tile is skipped without reading it from PSRAM, which the text layer and
 * the foreground are mostly made of. Sets with more tiles than this mark
 * none. */
#define S16_MAX_TILES 32768
static uint32_t S16_RAM_DATA tile_empty[S16_MAX_TILES / 32];

void s16_video_scan_tiles(void)
{
#if S16_TILE_SRAM_TEST
    memcpy(test_tiles, m.part[S16_P_TILES] + 32 * 0x400, sizeof(test_tiles));
#endif
    const uint32_t *gfx = (const uint32_t *)m.part[S16_P_TILES];
    const uint32_t n = m.part_size[S16_P_TILES] / 32;
    memset(tile_empty, 0, sizeof(tile_empty));
    if (!gfx || n > S16_MAX_TILES)
        return;
    for (uint32_t t = 0; t < n; t++)
    {
        uint32_t any = 0;
        for (int r = 0; r < 8; r++)
            any |= gfx[t * 8 + r];
        if (!any)
            tile_empty[t >> 5] |= 1u << (t & 31);
    }
}

static inline int tile_is_empty(uint32_t code)
{
    code &= S16_MAX_TILES - 1;
    return (tile_empty[code >> 5] >> (code & 31)) & 1;
}

/* which of the text layer's 28 rows show a tile (text_row's tiles) */
static void S16_HOT(text_rows_scan)(void)
{
    const uint32_t tmask = TILE_MASK;
    const uint32_t bank = (uint32_t)m.tile_bank[0] << 12;
    uint32_t rows = 0;
    for (int r = 0; r < S16_H / 8; r++)
    {
        const uint16_t *row = &m.textram[r * 64 + 24];
        for (int c = 0; c < S16_W / 8; c++)
            if (!tile_is_empty((bank + (row[c] & 0x1ff)) & tmask))
            {
                rows |= 1u << r;
                break;
            }
    }
    text_rows = rows;
}

/* pixels [x0, x1) of screen row y of a scrolling layer with these scroll
 * values (MAME's draw_virtual_tilemap), into d; opaque: the background;
 * pri: the priorities to mark, or 0 */
static void S16_HOT(layer_span)(uint16_t *d, int x0, int x1, int y, uint16_t pages, int xscroll, int yscroll,
                                int opaque, int pri)
{
    const uint32_t *gfx = TILE_GFX;
    const uint32_t tmask = TILE_MASK;
    const int vy = (y + yscroll) & 511;
    const int qy = (vy >> 8) << 1;
    const uint16_t *rowbase[2];
    for (int qx = 0; qx < 2; qx++)
    {
        const int page = (pages >> (4 * (qy | qx))) & 15;
        rowbase[qx] = &m.tileram[page * 0x800 + ((vy & 255) >> 3) * 64];
    }
    const int ty = vy & 7;
    const uint32_t bank0 = (uint32_t)m.tile_bank[0] << 12, bank1 = (uint32_t)m.tile_bank[1] << 12;
    int vx = (x0 + xscroll) & 1023;
    int x = x0;
    const uint32_t banks[2] = {bank0, bank1};
    const uint32_t *grow = gfx + ty; /* row ty of tile 0 */
    while (x < x1)
    {
        if ((vx & 7) == 0 && x + 8 <= x1)
        {
            /* a run of whole tiles, up to the end of the span or of the page */
            int run = (x1 - x) >> 3;
            const int toend = (512 - (vx & 511)) >> 3;
            if (run > toend)
                run = toend;
            const uint16_t *tp = &rowbase[vx >> 9][(vx & 511) >> 3];
            uint16_t *o = d + x;
            const int xe = x + 8 * run;
            if (opaque)
            {
                for (int xx = x; xx < xe; xx += 8, o += 8)
                {
                    const uint32_t data = *tp++;
                    const uint32_t code = (banks[(data >> 12) & 1] | (data & 0xfff)) & tmask;
                    const uint32_t px = grow[code * 8];
                    const uint16_t *pal = &pal16[(data >> 3) & 0x3f8];
#define S16_OPQ(k) o[k] = pal[(px >> (4 * (k))) & 7]
                    S16_OPQ(0); S16_OPQ(1); S16_OPQ(2); S16_OPQ(3);
                    S16_OPQ(4); S16_OPQ(5); S16_OPQ(6); S16_OPQ(7);
#undef S16_OPQ
                    if (pri && xx < spr_x1 && xx + 8 > spr_x0)
                    {
                        const uint8_t mark = (data & 0x8000) ? 2 : 1;
                        uint8_t *rp = &row_pri[xx];
#define S16_OPM(k) rp[k] = ((px >> (4 * (k))) & 7) ? mark : 0
                        S16_OPM(0); S16_OPM(1); S16_OPM(2); S16_OPM(3);
                        S16_OPM(4); S16_OPM(5); S16_OPM(6); S16_OPM(7);
#undef S16_OPM
                    }
                }
            }
            else
            {
                for (int xx = x; xx < xe; xx += 8, o += 8)
                {
                    const uint32_t data = *tp++;
                    const uint32_t code = (banks[(data >> 12) & 1] | (data & 0xfff)) & tmask;
                    if (tile_is_empty(code))
                        continue;
                    const uint32_t px = grow[code * 8];
                    if (!px)
                        continue;
                    const uint16_t *pal = &pal16[(data >> 3) & 0x3f8];
                    if (pri && xx < spr_x1 && xx + 8 > spr_x0)
                    {
                        const uint8_t mark = (data & 0x8000) ? 4 : 2;
                        uint8_t *rp = &row_pri[xx];
#define S16_TRM(k)                                                                                                     \
    {                                                                                                                  \
        const uint32_t c = (px >> (4 * (k))) & 7;                                                                      \
        if (c)                                                                                                         \
        {                                                                                                              \
            o[k] = pal[c];                                                                                             \
            rp[k] |= mark;                                                                                             \
        }                                                                                                              \
    }
                        S16_TRM(0); S16_TRM(1); S16_TRM(2); S16_TRM(3);
                        S16_TRM(4); S16_TRM(5); S16_TRM(6); S16_TRM(7);
#undef S16_TRM
                    }
                    else if (((px - 0x11111111u) & ~px & 0x88888888u) == 0)
                    {
                        /* no pen 0 among the 8 (pens are 0-7): all drawn */
#define S16_TRS(k) o[k] = pal[(px >> (4 * (k))) & 7]
                        S16_TRS(0); S16_TRS(1); S16_TRS(2); S16_TRS(3);
                        S16_TRS(4); S16_TRS(5); S16_TRS(6); S16_TRS(7);
#undef S16_TRS
                    }
                    else
                    {
#define S16_TRN(k)                                                                                                     \
    {                                                                                                                  \
        const uint32_t c = (px >> (4 * (k))) & 7;                                                                      \
        if (c)                                                                                                         \
            o[k] = pal[c];                                                                                             \
    }
                        S16_TRN(0); S16_TRN(1); S16_TRN(2); S16_TRN(3);
                        S16_TRN(4); S16_TRN(5); S16_TRN(6); S16_TRN(7);
#undef S16_TRN
                    }
                }
            }
            x = xe;
            vx = (vx + 8 * run) & 1023;
            continue;
        }
        const int px0 = vx & 7;
        int n = 8 - px0;
        if (n > x1 - x)
            n = x1 - x;
        const uint16_t data = rowbase[vx >> 9][(vx & 511) >> 3];
        const uint32_t code = (((data & 0x1000) ? bank1 : bank0) | (data & 0xfff)) & tmask;
        const uint16_t *pal = &pal16[((data >> 6) & 0x7f) << 3];
        uint16_t *o = d + x;
        if (tile_is_empty(code))
        {
            if (opaque)
            {
                const uint16_t c0 = pal[0];
                for (int k = 0; k < n; k++)
                    o[k] = c0;
                if (pri && x < spr_x1 && x + n > spr_x0)
                    for (int k = 0; k < n; k++)
                        row_pri[x + k] = 0;
            }
            x += n;
            vx = (vx + n) & 1023;
            continue;
        }
        uint32_t px = gfx[code * 8 + (uint32_t)ty] >> (4 * px0);
        if (opaque)
        {
            for (int k = 0; k < n; k++, px >>= 4)
                o[k] = pal[px & 7];
            if (pri && x < spr_x1 && x + n > spr_x0)
            {
                const uint8_t mark = (data & 0x8000) ? 2 : 1;
                px = gfx[code * 8 + (uint32_t)ty] >> (4 * px0);
                for (int k = 0; k < n; k++, px >>= 4)
                    row_pri[x + k] = (px & 7) ? mark : 0;
            }
        }
        else if (px)
        {
            for (int k = 0; k < n; k++, px >>= 4)
                if (px & 7)
                    o[k] = pal[px & 7];
            if (pri && x < spr_x1 && x + n > spr_x0)
            {
                const uint8_t mark = (data & 0x8000) ? 4 : 2;
                px = gfx[code * 8 + (uint32_t)ty] >> (4 * px0);
                for (int k = 0; k < n; k++, px >>= 4)
                    if (px & 7)
                        row_pri[x + k] |= mark;
            }
        }
        x += n;
        vx = (vx + n) & 1023;
    }
}

/* MAME's tilemap_16b_draw_layer for screen row y: which 0 the foreground,
 * 1 the background */
static void S16_HOT(layer_row)(uint16_t *d, int which, int y, int pri)
{
    const uint16_t xscroll = m.latched_xscroll[which];
    const uint16_t yscroll = m.latched_yscroll[which];
    const uint16_t pages = m.latched_page[which];
    const int opaque = which == 1;
    const uint16_t rowscroll = m.textram[0xf80 / 2 + 0x40 / 2 * which + y / 8];
    uint16_t effx = (xscroll & 0x8000) ? rowscroll : xscroll;
    uint16_t effpages = pages;
    int alt = (rowscroll & 0x8000) != 0;
    if (alt)
    {
        effx = m.latched_xscroll[which + 2];
        effpages = m.latched_page[which + 2];
    }
    const int sx = (0xc0 - effx) & 0x3ff;
    if (yscroll & 0x8000)
    {
        /* column scroll: a Y per 16 pixels, the columns starting at -8 */
        for (int x = -8; x < S16_W; x += 16)
        {
            int effy = m.textram[0xf16 / 2 + 0x40 / 2 * which + (x + 8) / 16];
            if (alt)
                effy = m.latched_yscroll[which + 2];
            const int xa = x < 0 ? 0 : x, xb = x + 16 > S16_W ? S16_W : x + 16;
            layer_span(d, xa, xb, y, effpages, sx, effy & 0x1ff, opaque, pri);
        }
    }
    else
    {
        const int effy = alt ? m.latched_yscroll[which + 2] : yscroll;
        layer_span(d, 0, S16_W, y, effpages, sx, effy & 0x1ff, opaque, pri);
    }
}

/* the text layer: 64x28 tiles shown from column 24 */
static void S16_HOT(text_row)(uint16_t *d, int y, int pri)
{
    if (!((text_rows >> (y >> 3)) & 1))
        return;
    const uint32_t *gfx = TILE_GFX;
    const uint32_t tmask = TILE_MASK;
    const uint16_t *row = &m.textram[(y >> 3) * 64 + 24];
    const int ty = y & 7;
    const uint32_t bank = (uint32_t)m.tile_bank[0] << 12;
    for (int c = 0; c < S16_W / 8; c++)
    {
        const uint16_t data = row[c];
        const uint32_t code = (bank + (data & 0x1ff)) & tmask;
        if (tile_is_empty(code))
            continue;
        uint32_t px = gfx[code * 8 + (uint32_t)ty];
        if (!px)
            continue;
        const uint16_t *pal = &pal16[((data >> 9) & 7) << 3];
        uint16_t *o = d + c * 8;
        if (pri && c * 8 < spr_x1 && c * 8 + 8 > spr_x0)
        {
            const uint8_t mark = (data & 0x8000) ? 8 : 4;
            uint8_t *rp = &row_pri[c * 8];
#define S16_TXM(k)                                                                                                     \
    {                                                                                                                  \
        const uint32_t p = (px >> (4 * (k))) & 7;                                                                      \
        if (p)                                                                                                         \
        {                                                                                                              \
            o[k] = pal[p];                                                                                             \
            rp[k] |= mark;                                                                                             \
        }                                                                                                              \
    }
            S16_TXM(0); S16_TXM(1); S16_TXM(2); S16_TXM(3);
            S16_TXM(4); S16_TXM(5); S16_TXM(6); S16_TXM(7);
#undef S16_TXM
        }
        else
        {
#define S16_TXN(k)                                                                                                     \
    {                                                                                                                  \
        const uint32_t p = (px >> (4 * (k))) & 7;                                                                      \
        if (p)                                                                                                         \
            o[k] = pal[p];                                                                                             \
    }
            S16_TXN(0); S16_TXN(1); S16_TXN(2); S16_TXN(3);
            S16_TXN(4); S16_TXN(5); S16_TXN(6); S16_TXN(7);
#undef S16_TXN
        }
    }
}

/* a pixel's shadow or highlight (bit 15: its colour's) */
static inline uint16_t S16_HOT(effect)(uint16_t p)
{
    const uint8_t *e = eff5[p >> 15];
    return (uint16_t)((e[(p >> 10) & 31] << 10) | (e[(p >> 5) & 31] << 5) | e[p & 31]);
}

void S16_HOT(s16_render_rows)(uint16_t *fb, int stride, int y0, int y1)
{
    if (m.set < 0)
        return;
    if (y1 > S16_H)
        y1 = S16_H;
    if (y0 >= y1)
        return;
    S16_PROF_START(t0);
    const int vm = s16_video_mask;
    for (int y = y0; y < y1; y++)
    {
        uint16_t *d = fb + (y - y0) * stride;
        /* the sprites step on every line, as the chip does */
        S16_PROF_START(t2);
        sprites_line(y);
        if (!(vm & 8))
        {
            for (int x = spr_x0; x < spr_x1; x++)
                row_spr[x] = 0xffff;
            spr_x0 = S16_W;
            spr_x1 = 0;
        }
        S16_PROF_ADD(6, t2);
        if (!m.display_enable)
        {
            for (int x = 0; x < S16_W; x++)
                d[x] = 0;
            for (int x = spr_x0; x < spr_x1; x++)
                row_spr[x] = 0xffff;
            continue;
        }
        const int pri = spr_x0 < spr_x1;
        S16_PROF_START(t1);
        if (vm & 4)
            layer_row(d, 1, y, pri);
        else
        {
            for (int x = 0; x < S16_W; x++)
            {
                d[x] = 0;
                row_pri[x] = 0;
            }
        }
        S16_PROF_ADD(9, t1);
        S16_PROF_START(t4);
        if (vm & 2)
            layer_row(d, 0, y, pri);
        S16_PROF_ADD(8, t4);
        S16_PROF_START(t5);
        if (vm & 1)
            text_row(d, y, pri);
        S16_PROF_ADD(10, t5);
        S16_PROF_ADD(5, t1);
        S16_PROF_START(t3);
        const int ns = spans_coarse ? 1 : nspans;
        for (int i = 0; i < ns; i++)
        {
            const int xa = spans_coarse ? spr_x0 : span_a[i], xb = spans_coarse ? spr_x1 : span_b[i];
            for (int x = xa; x < xb; x++)
            {
                const uint16_t s = row_spr[x];
                if (s == 0xffff)
                    continue;
                row_spr[x] = 0xffff;
                const int p = (s >> 10) & 3;
                if ((1 << p) > row_pri[x])
                {
                    if ((s & 0x03f0) == 0x03f0)
                        d[x] = effect(d[x]);
                    else
                        d[x] = pal16[0x400 | (s & 0x3ff)];
                }
            }
        }
        S16_PROF_ADD(6, t3);
    }
    S16_PROF_ADD(4, t0);
}
