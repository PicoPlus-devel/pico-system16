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
    out_size[S16_P_MAIN] = 2 * main_half;
    out_size[S16_P_SPRITES] = 2 * spr_half;
    out_size[S16_P_TILES] = tiles_raw_size / 3 * 4; /* 8 rows of 3 bytes -> 8 rows of 4 */
    out_size[S16_P_SOUND] = s16_region_size(set, v, S16_R_SOUND);
    if (s->variant_cpu[v])
        out_size[S16_P_OPCODES] = out_size[S16_P_MAIN];
    if (s->variant_mcu[v] == 1)
        out_size[S16_P_MCU] = s16_region_size(set, v, S16_R_MCU);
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
