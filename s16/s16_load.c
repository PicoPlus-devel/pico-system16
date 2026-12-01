/*
 * Loading a set: the ROM files into their regions, then the parts the
 * machine runs from, after MAME's sega/segas16b.cpp (license BSD-3-Clause,
 * Aaron Giles): its ROM layouts and gfx_segas16b.
 *
 *   - The 68000's program: a byte from each of two files in turn
 *     (ROM_LOAD16_BYTE), made 16-bit words in the host's byte order.
 *   - The tiles: MAME's gfx_8x8x3_planar, three bit planes, each a third of
 *     the region, a byte per row of 8 pixels, the leftmost in bit 7; pen bit
 *     2 in the last third. The core keeps a tile as 8 rows of 32 bits, 4 bits
 *     a pixel, the leftmost in the low nibble.
 *   - The sprites: 16-bit words, high byte first (ROM_REGION16_BE), made
 *     words in the host's byte order; 4 pixels a word, the leftmost in the
 *     top nibble, as the sprite chip reads them.
 *   - The sound CPU's region and the 8751's program, as they are.
 *
 * The program's and the sprites' lanes are put together in place: the even
 * lane is loaded into the upper half of the part, the odd one into memory
 * of its own, and the words are made from the start, which never overtakes
 * what is still to be read. A file MAME loads in two halves (ROM_CONTINUE)
 * goes to memory of its own first.
 */
#include "s16_internal.h"
#include "fd1089.h"

#include <stdlib.h>

typedef struct
{
    const s16_set_info_t *s;
    uint8_t *region[S16_R_COUNT];
    uint32_t size[S16_R_COUNT];  /* the variant's sizes of the regions */
    uint8_t own[S16_R_COUNT];    /* the region is memory of its own (freed after) */
    uint8_t *staging[64];        /* the files loaded in two halves */
    void *(*alloc)(uint32_t);
    int failed;
} load_ctx_t;

static uint8_t *dest(void *arg, int i)
{
    load_ctx_t *c = (load_ctx_t *)arg;
    const s16_romfile_t *f = &c->s->files[i];
    if (!c->region[f->region])
        return NULL;
    const uint32_t end = f->cont ? (f->offset > f->cont ? f->offset : f->cont) + f->size / 2 : f->offset + f->size;
    if (end > c->size[f->region])
    {
        c->failed = 1; /* a table error: the file does not fit the region */
        return NULL;
    }
    if (f->cont)
    {
        if (!c->staging[i])
            c->staging[i] = (uint8_t *)c->alloc(f->size);
        if (!c->staging[i])
            c->failed = 1;
        return c->staging[i];
    }
    return c->region[f->region] + f->offset;
}

/* even and odd bytes, n of each, into n words at out; even may be the upper
 * half of out */
static void join_words(uint16_t *out, const uint8_t *even, const uint8_t *odd, uint32_t n)
{
    for (uint32_t k = 0; k < n; k++)
    {
        const uint16_t w = (uint16_t)((even[k] << 8) | odd[k]);
        out[k] = w;
    }
}

/* gfx_8x8x3_planar to 4 bits a pixel */
static void convert_tiles(const uint8_t *planes, uint32_t plane_size, uint32_t *out)
{
    const uint32_t ntiles = plane_size / 8;
    const uint8_t *p0 = planes, *p1 = planes + plane_size, *p2 = planes + 2 * plane_size;
    for (uint32_t t = 0; t < ntiles; t++)
        for (int r = 0; r < 8; r++)
        {
            const uint32_t o = t * 8 + (uint32_t)r;
            const uint8_t b0 = p0[o], b1 = p1[o], b2 = p2[o];
            uint32_t w = 0;
            for (int x = 0; x < 8; x++)
            {
                const int s = 7 - x;
                const uint32_t pen = (uint32_t)((((b2 >> s) & 1) << 2) | (((b1 >> s) & 1) << 1) | ((b0 >> s) & 1));
                w |= pen << (4 * x);
            }
            out[o] = w;
        }
}

void s16_part_sizes(s16_set_id_t set, int v, uint32_t *sizes)
{
    const s16_set_info_t *s = &s16_sets[set];
    for (int p = 0; p < S16_P_COUNT; p++)
        sizes[p] = 0;
    sizes[S16_P_MAIN] = 2 * s16_region_size(set, v, S16_R_MAIN_EVEN);
    sizes[S16_P_SPRITES] = 2 * s16_region_size(set, v, S16_R_SPRITES_EVEN);
    sizes[S16_P_TILES] = s16_region_size(set, v, S16_R_TILES) / 3 * 4; /* 8 rows of 3 bytes -> 8 rows of 4 */
    sizes[S16_P_SOUND] = s16_region_size(set, v, S16_R_SOUND);
    if (s->variant_cpu[v])
        sizes[S16_P_OPCODES] = sizes[S16_P_MAIN];
    if (s->variant_mcu[v] == 1)
        sizes[S16_P_MCU] = s16_region_size(set, v, S16_R_MCU);
}

s16_files_t s16_load(s16_set_id_t set, int v, const s16_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                     void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes)
{
    const s16_set_info_t *s = &s16_sets[set];
    load_ctx_t c;
    memset(&c, 0, sizeof(c));
    c.s = s;
    c.alloc = alloc;
    for (int r = 0; r < S16_R_COUNT; r++)
        c.size[r] = s16_region_size(set, v, r);
    uint8_t *out[S16_P_COUNT];
    uint32_t out_size[S16_P_COUNT];
    for (int p = 0; p < S16_P_COUNT; p++)
    {
        out[p] = NULL;
        out_size[p] = 0;
        parts[p] = NULL;
        part_sizes[p] = 0;
    }
    uint8_t *tiles_raw = NULL;

    const uint32_t main_half = s16_region_size(set, v, S16_R_MAIN_EVEN);
    const uint32_t spr_half = s16_region_size(set, v, S16_R_SPRITES_EVEN);
    const uint32_t tiles_raw_size = s16_region_size(set, v, S16_R_TILES);
    s16_part_sizes(set, v, out_size);
    for (int p = 0; p < S16_P_COUNT; p++)
    {
        if (!out_size[p])
            continue;
        out[p] = (uint8_t *)alloc(out_size[p]);
        if (!out[p])
            goto fail;
        memset(out[p], 0, out_size[p]);
    }
    tiles_raw = (uint8_t *)alloc(tiles_raw_size);
    if (!tiles_raw)
        goto fail;
    memset(tiles_raw, 0, tiles_raw_size);
    c.region[S16_R_MAIN_EVEN] = out[S16_P_MAIN] + main_half;
    c.region[S16_R_SPRITES_EVEN] = out[S16_P_SPRITES] + spr_half;
    c.region[S16_R_TILES] = tiles_raw;
    c.region[S16_R_SOUND] = out[S16_P_SOUND];
    c.region[S16_R_MCU] = out[S16_P_MCU];
    static const uint8_t own[] = {S16_R_MAIN_ODD, S16_R_SPRITES_ODD, S16_R_KEY};
    for (unsigned k = 0; k < sizeof(own); k++)
    {
        const int r = own[k];
        const uint32_t rsize = s16_region_size(set, v, r);
        if (!rsize)
            continue;
        c.region[r] = (uint8_t *)alloc(rsize);
        if (!c.region[r])
            goto fail;
        c.own[r] = 1;
        memset(c.region[r], 0, rsize);
    }

    const s16_files_t want = s16_variant_files(set, v);
    s16_files_t got = s16_load_files(set, want, io, dir, dest, &c);
    if (c.failed)
        goto fail;
    if (got != want)
        goto out;

    /* the files in two halves */
    for (int i = 0; i < s->nfiles; i++)
    {
        if (!c.staging[i])
            continue;
        const s16_romfile_t *f = &s->files[i];
        uint8_t *r = c.region[f->region];
        memcpy(r + f->offset, c.staging[i], f->size / 2);
        memcpy(r + f->cont, c.staging[i] + f->size / 2, f->size / 2);
        free_fn(c.staging[i]);
        c.staging[i] = NULL;
    }

    join_words((uint16_t *)out[S16_P_MAIN], c.region[S16_R_MAIN_EVEN], c.region[S16_R_MAIN_ODD], main_half);
    join_words((uint16_t *)out[S16_P_SPRITES], c.region[S16_R_SPRITES_EVEN], c.region[S16_R_SPRITES_ODD],
               spr_half);
    if (s->variant_cpu[v])
        s16_fd1089_decrypt((s16_fd1089_t)s->variant_cpu[v], c.region[S16_R_KEY], (uint16_t *)out[S16_P_MAIN],
                           (uint16_t *)out[S16_P_OPCODES], out_size[S16_P_MAIN] / 2);
    convert_tiles(tiles_raw, tiles_raw_size / 3, (uint32_t *)out[S16_P_TILES]);
    free_fn(tiles_raw);
    tiles_raw = NULL;

    for (int r = 0; r < S16_R_COUNT; r++)
        if (c.own[r])
        {
            free_fn(c.region[r]);
            c.own[r] = 0;
        }
    for (int p = 0; p < S16_P_COUNT; p++)
    {
        parts[p] = out[p];
        part_sizes[p] = out_size[p];
    }
    return got;

fail:
    got = 0;
out:
    for (int i = 0; i < 64; i++)
        if (c.staging[i])
            free_fn(c.staging[i]);
    if (tiles_raw)
        free_fn(tiles_raw);
    for (int r = 0; r < S16_R_COUNT; r++)
        if (c.own[r])
            free_fn(c.region[r]);
    for (int p = 0; p < S16_P_COUNT; p++)
        if (out[p])
            free_fn(out[p]);
    return got;
}

/* ---------------------------------------------------------------------------
 * A window of a part at a time (the flash store), the same bytes as
 * s16_load's: each file that holds bytes of the window is streamed up to the
 * last of them (romload.c), and only those bytes are kept, at their places
 * in the window: a lane's every other byte, a tile plane's slice. What no
 * file covers stays zero, as in s16_load.
 * ------------------------------------------------------------------------ */
typedef struct
{
    int region;
    uint32_t r0, r1; /* the region's bytes wanted */
    uint8_t *dst;    /* where byte r0 goes */
    uint32_t stride; /* 1, or 2 for a lane of 16-bit words */
} want_t;

typedef struct
{
    const s16_set_info_t *s;
    want_t w[3];
    int nw;
} window_t;

/* the file's half h (0, or 1 for the second of a ROM_CONTINUE file): its
 * bytes fa..fb-1, which go to the region from ra */
static int file_half(const s16_romfile_t *f, int h, uint32_t *fa, uint32_t *fb, uint32_t *ra)
{
    if (h && !f->cont)
        return 0;
    const uint32_t half = f->cont ? f->size / 2 : f->size;
    *fa = h ? half : 0;
    *fb = h ? f->size : half;
    *ra = h ? f->cont : f->offset;
    return 1;
}

static void window_put(void *arg, int i, uint32_t ofs, const uint8_t *src, uint32_t n)
{
    const window_t *c = (const window_t *)arg;
    const s16_romfile_t *f = &c->s->files[i];
    for (int h = 0; h < 2; h++)
    {
        uint32_t fa, fb, ra;
        if (!file_half(f, h, &fa, &fb, &ra))
            break;
        const uint32_t a = ofs > fa ? ofs : fa, b = ofs + n < fb ? ofs + n : fb;
        if (a >= b)
            continue;
        for (int k = 0; k < c->nw; k++)
        {
            const want_t *w = &c->w[k];
            if (w->region != f->region)
                continue;
            uint32_t x = ra + (a - fa), y = ra + (b - fa);
            if (x < w->r0)
                x = w->r0;
            if (y > w->r1)
                y = w->r1;
            if (x >= y)
                continue;
            const uint8_t *from = src + (fa + (x - ra) - ofs);
            uint8_t *to = w->dst + (x - w->r0) * w->stride;
            if (w->stride == 1)
                memcpy(to, from, y - x);
            else
                for (uint32_t q = 0; q < y - x; q++)
                    to[2 * q] = from[q];
        }
    }
}

/* how much of the file the window needs: its bytes up to the last wanted */
static uint32_t window_until(const window_t *c, const s16_romfile_t *f)
{
    uint32_t until = 0;
    for (int h = 0; h < 2; h++)
    {
        uint32_t fa, fb, ra;
        if (!file_half(f, h, &fa, &fb, &ra))
            break;
        for (int k = 0; k < c->nw; k++)
        {
            const want_t *w = &c->w[k];
            if (w->region != f->region)
                continue;
            const uint32_t x = ra > w->r0 ? ra : w->r0;
            const uint32_t y = ra + (fb - fa) < w->r1 ? ra + (fb - fa) : w->r1;
            if (x < y && fa + (y - ra) > until)
                until = fa + (y - ra);
        }
    }
    return until;
}

static int window_stream(const window_t *c, s16_set_id_t set, int v, const s16_io_t *io, const s16_locs_t *locs,
                         s16_stream_t *st)
{
    const s16_files_t want = s16_variant_files(set, v);
    for (int i = 0; i < c->s->nfiles; i++)
    {
        if (!(want >> i & 1))
            continue;
        const uint32_t until = window_until(c, &c->s->files[i]);
        if (until && !s16_stream_file(set, i, io, locs, st, until, window_put, (void *)c))
            return 0;
    }
    return 1;
}

int s16_load_key(s16_set_id_t set, int v, const s16_io_t *io, const s16_locs_t *locs, s16_stream_t *st,
                 uint8_t *key)
{
    const uint32_t n = s16_region_size(set, v, S16_R_KEY);
    if (!n || n > S16_KEY_BYTES)
        return 0;
    memset(key, 0, S16_KEY_BYTES);
    window_t c;
    memset(&c, 0, sizeof(c));
    c.s = &s16_sets[set];
    c.w[0] = (want_t){S16_R_KEY, 0, n, key, 1};
    c.nw = 1;
    return window_stream(&c, set, v, io, locs, st);
}

int s16_load_window(s16_set_id_t set, int v, const s16_io_t *io, const s16_locs_t *locs, s16_stream_t *st,
                    const uint8_t *key, int part, uint32_t ofs, uint32_t size, uint8_t *buf)
{
    const s16_set_info_t *s = &s16_sets[set];
    uint32_t sizes[S16_P_COUNT];
    s16_part_sizes(set, v, sizes);
    if (part < 0 || part >= S16_P_COUNT || !size || ofs + size > sizes[part])
        return 0;
    window_t c;
    memset(&c, 0, sizeof(c));
    c.s = s;
    memset(buf, 0, size);
    uint8_t *raw = NULL;
    uint32_t rows = 0;
    switch (part)
    {
    case S16_P_MAIN:
    case S16_P_OPCODES:
    case S16_P_SPRITES:
    {
        if ((ofs | size) & 1)
            return 0;
        const int sprites = part == S16_P_SPRITES;
        const uint32_t k0 = ofs / 2, k1 = (ofs + size) / 2;
        /* a word is (even << 8) | odd, the host little-endian (join_words) */
        c.w[0] = (want_t){sprites ? S16_R_SPRITES_EVEN : S16_R_MAIN_EVEN, k0, k1, buf + 1, 2};
        c.w[1] = (want_t){sprites ? S16_R_SPRITES_ODD : S16_R_MAIN_ODD, k0, k1, buf, 2};
        c.nw = 2;
        break;
    }
    case S16_P_TILES:
    {
        /* a row of a tile: a byte of each of the three planes (convert_tiles) */
        if ((ofs | size) & 31)
            return 0;
        const uint32_t ps = s16_region_size(set, v, S16_R_TILES) / 3;
        const uint32_t o0 = ofs / 4;
        rows = size / 4;
        raw = buf + size;
        memset(raw, 0, 3 * rows);
        for (int k = 0; k < 3; k++)
            c.w[k] = (want_t){S16_R_TILES, k * ps + o0, k * ps + o0 + rows, raw + k * rows, 1};
        c.nw = 3;
        break;
    }
    case S16_P_SOUND:
        c.w[0] = (want_t){S16_R_SOUND, ofs, ofs + size, buf, 1};
        c.nw = 1;
        break;
    case S16_P_MCU:
        c.w[0] = (want_t){S16_R_MCU, ofs, ofs + size, buf, 1};
        c.nw = 1;
        break;
    default:
        return 0;
    }
    if (!window_stream(&c, set, v, io, locs, st))
        return 0;
    if (part == S16_P_TILES)
        convert_tiles(raw, rows, (uint32_t *)buf);
    if ((part == S16_P_MAIN || part == S16_P_OPCODES) && s->variant_cpu[v])
    {
        if (!key)
            return 0;
        s16_fd1089_decrypt_range((s16_fd1089_t)s->variant_cpu[v], key, (uint16_t *)buf, ofs / 2, size / 2,
                                 part == S16_P_OPCODES);
    }
    return 1;
}
