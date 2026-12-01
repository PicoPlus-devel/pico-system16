/*
 * The flash store, see s16_store.h.
 *
 * A copy: the files located once (s16_locate), the FD1089 key read, then the
 * parts in order, a window at a time (64 KB, 32 KB for the tiles), each
 * window programmed in 4 KB pieces, the flash erased a block ahead of them,
 * the slot's first block (the header's) first; the header last, so that a
 * copy cut short is never taken for a whole one. Then the slot is read back:
 * the header and the CRC of the data.
 */
#include "s16_store.h"

#include <stddef.h>
#include <string.h>

#include "miniz.h"

#define MAGIC 0x46363153u /* "S16F" */
#define LAYOUT 1u         /* the parts' format (s16_load.c); a change invalidates every copy */

typedef struct
{
    uint32_t magic, layout;
    char folder[16];
    uint8_t set, variant, pad[2];
    uint32_t part_ofs[S16_P_COUNT]; /* from the slot's start, 0: none */
    uint32_t part_size[S16_P_COUNT];
    uint32_t crc_files; /* the variant's files' CRCs */
    uint32_t crc_data;  /* the parts, in order */
} hdr_t;

static uint32_t align(uint32_t x, uint32_t n)
{
    return (x + n - 1) / n * n;
}

/* the header a copy of the variant has, but for the data's CRC */
static void header_for(hdr_t *h, s16_set_id_t set, int v)
{
    const s16_set_info_t *s = &s16_sets[set];
    memset(h, 0, sizeof(*h));
    h->magic = MAGIC;
    h->layout = LAYOUT;
    strncpy(h->folder, s->folder, sizeof(h->folder) - 1);
    h->set = (uint8_t)set;
    h->variant = (uint8_t)v;
    s16_part_sizes(set, v, h->part_size);
    uint32_t o = S16_STORE_HEADER;
    for (int p = 0; p < S16_P_COUNT; p++)
        if (h->part_size[p])
        {
            h->part_ofs[p] = o;
            o += align(h->part_size[p], 4096);
        }
    const s16_files_t want = s16_variant_files(set, v);
    mz_ulong c = MZ_CRC32_INIT;
    for (int i = 0; i < s->nfiles; i++)
        if (want >> i & 1)
            c = mz_crc32(c, (const uint8_t *)&s->files[i].crc, 4);
    h->crc_files = (uint32_t)c;
}

uint32_t s16_store_need(s16_set_id_t set, int v)
{
    hdr_t h;
    header_for(&h, set, v);
    uint32_t end = S16_STORE_HEADER;
    for (int p = 0; p < S16_P_COUNT; p++)
        if (h.part_size[p])
            end = h.part_ofs[p] + align(h.part_size[p], 4096);
    return align(end, S16_STORE_BLOCK);
}

static uint32_t data_crc(const uint8_t *slot, const hdr_t *h)
{
    mz_ulong c = MZ_CRC32_INIT;
    for (int p = 0; p < S16_P_COUNT; p++)
        if (h->part_size[p])
            c = mz_crc32(c, slot + h->part_ofs[p], h->part_size[p]);
    return (uint32_t)c;
}

int s16_store_valid(const s16_flash_t *fl, s16_set_id_t set, int v)
{
    if (!fl->base || s16_store_need(set, v) > fl->room)
        return 0;
    hdr_t want;
    header_for(&want, set, v);
    const hdr_t *have = (const hdr_t *)fl->base;
    if (memcmp(have, &want, offsetof(hdr_t, crc_data)) != 0)
        return 0;
    return data_crc(fl->base, have) == have->crc_data;
}

int s16_store_holds(const s16_flash_t *fl, s16_set_id_t *set, int *v)
{
    if (!fl->base)
        return 0;
    const hdr_t *h = (const hdr_t *)fl->base;
    if (h->magic != MAGIC || h->layout != LAYOUT || h->set >= S16_SET_COUNT ||
        h->variant >= s16_sets[h->set].nvariants)
        return 0;
    *set = (s16_set_id_t)h->set;
    *v = h->variant;
    return 1;
}

void s16_store_parts(const s16_flash_t *fl, s16_set_id_t set, int v, const uint8_t **parts, uint32_t *sizes)
{
    hdr_t h;
    header_for(&h, set, v);
    for (int p = 0; p < S16_P_COUNT; p++)
    {
        parts[p] = h.part_size[p] ? fl->base + h.part_ofs[p] : NULL;
        sizes[p] = h.part_size[p];
    }
}

typedef struct
{
    const s16_flash_t *fl;
    uint32_t span;   /* the bytes the copy takes */
    uint32_t erased; /* the slot's bytes erased so far */
    uint32_t done;   /* the data written so far (for step) */
    uint32_t total;
} writer_t;

/* data (len bytes, SRAM) to the slot at `at`: the blocks it reaches erased
 * first; len padded to whole pages with 0xff past it (data has room) */
static void program(writer_t *w, uint32_t at, uint8_t *data, uint32_t len)
{
    const s16_flash_t *fl = w->fl;
    while (w->erased < w->span && w->erased < at + len)
    {
        fl->erase(fl->ctx, fl->offset + w->erased, S16_STORE_BLOCK);
        w->erased += S16_STORE_BLOCK;
        if (fl->step)
            fl->step(fl->ctx, w->done, w->total);
    }
    const uint32_t padded = align(len, 256);
    memset(data + len, 0xff, padded - len);
    fl->program(fl->ctx, fl->offset + at, data, padded);
}

int s16_store_write(const s16_flash_t *fl, s16_set_id_t set, int v, const s16_io_t *io, const char *dir,
                    s16_store_mem_t *mem)
{
    const s16_set_info_t *s = &s16_sets[set];
    const uint32_t need = s16_store_need(set, v);
    if (!fl->base || need > fl->room)
        return S16_STORE_NOROOM;
    const s16_files_t want = s16_variant_files(set, v);
    if (s16_locate(set, want, io, dir, mem->locs) != want)
        return S16_STORE_FILES;
    if (s->variant_cpu[v] && !s16_load_key(set, v, io, mem->locs, &mem->stream, mem->key))
        return S16_STORE_FILES;

    hdr_t h;
    header_for(&h, set, v);
    writer_t w;
    memset(&w, 0, sizeof(w));
    w.fl = fl;
    w.span = need;
    for (int p = 0; p < S16_P_COUNT; p++)
        w.total += h.part_size[p];
    mz_ulong crc = MZ_CRC32_INIT;
    uint8_t *const buf = mem->window;
    for (int p = 0; p < S16_P_COUNT; p++)
    {
        const uint32_t size = h.part_size[p];
        const uint32_t win = p == S16_P_TILES ? S16_STORE_WINDOW / 2 : S16_STORE_WINDOW;
        for (uint32_t o = 0; o < size; o += win)
        {
            const uint32_t n = size - o < win ? size - o : win;
            if (!s16_load_window(set, v, io, mem->locs, &mem->stream, mem->key, p, o, n, buf))
                return S16_STORE_FILES;
            crc = mz_crc32(crc, buf, n);
            for (uint32_t k = 0; k < n; k += S16_STORE_PIECE)
            {
                const uint32_t len = n - k < S16_STORE_PIECE ? n - k : S16_STORE_PIECE;
                program(&w, h.part_ofs[p] + o + k, buf + k, len);
                w.done += len;
                if (fl->step)
                    fl->step(fl->ctx, w.done, w.total);
            }
        }
    }
    h.crc_data = (uint32_t)crc;
    uint8_t page[256];
    memset(page, 0xff, sizeof(page));
    memcpy(page, &h, sizeof(h));
    fl->program(fl->ctx, fl->offset, page, sizeof(page));
    if (fl->sync)
        fl->sync(fl->ctx);
    return s16_store_valid(fl, set, v) ? S16_STORE_OK : S16_STORE_VERIFY;
}
