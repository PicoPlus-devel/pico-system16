/*
 * A set's version for the flash store (pico_shared's flashstore_core.h): its
 * parts, and how to build a window of each from the ROM files. The board's
 * main.cpp and the host harness use it alike.
 */
#include <stdio.h>
#include <string.h>

#include "s16.h"

#define LAYOUT 1 /* the parts' format (s16_load.c); a change invalidates every copy */

static void *rd_open(void *ctx, const char *path)
{
    const s16_io_t *io = (const s16_io_t *)ctx;
    return io->open(io->ctx, path);
}

static int rd_read_at(void *ctx, void *file, uint32_t ofs, void *buf, uint32_t len)
{
    const s16_io_t *io = (const s16_io_t *)ctx;
    return io->read_at(io->ctx, file, ofs, buf, len);
}

static void rd_close(void *ctx, void *file)
{
    const s16_io_t *io = (const s16_io_t *)ctx;
    io->close(io->ctx, file);
}

/* the version's files found, and an FD1089 set's key read */
static int prepare(fs_set_t *s)
{
    const s16_flash_ctx_t *c = (const s16_flash_ctx_t *)s->ctx;
    const s16_files_t want = s16_variant_files(c->set, c->variant);
    if (s16_locate(c->set, want, c->io, c->dir, s->work->locs) != want)
        return 0;
    if (s16_sets[c->set].variant_cpu[c->variant] &&
        !s16_load_key(c->set, c->variant, &c->rd, s->work->locs, &s->work->stream, s->work->extra))
        return 0;
    return 1;
}

static int window(fs_set_t *s, int p, uint32_t ofs, uint32_t size, uint8_t *buf)
{
    const s16_flash_ctx_t *c = (const s16_flash_ctx_t *)s->ctx;
    return s16_load_window(c->set, c->variant, &c->rd, s->work->locs, &s->work->stream, s->work->extra, p, ofs,
                           size, buf);
}

void s16_flash_set(fs_set_t *s, s16_flash_ctx_t *ctx, s16_set_id_t set, int v, const s16_io_t *io,
                   const char *dir)
{
    const s16_set_info_t *si = &s16_sets[set];
    memset(ctx, 0, sizeof(*ctx));
    ctx->set = set;
    ctx->variant = v;
    ctx->io = io;
    ctx->dir = dir;
    ctx->rd.ctx = (void *)io;
    ctx->rd.open = rd_open;
    ctx->rd.read_at = rd_read_at;
    ctx->rd.close = rd_close;

    memset(s, 0, sizeof(*s));
    snprintf(s->owner, sizeof(s->owner), "picoSystem16 %s %s", si->folder, si->variant_set[v]);
    s->layout = LAYOUT;
    const s16_files_t want = s16_variant_files(set, v);
    for (int i = 0; i < si->nfiles; i++)
        if (want >> i & 1)
            s->files_crc = fs_crc_add(s->files_crc, si->files[i].crc);
    s->nparts = S16_P_COUNT;
    s16_part_sizes(set, v, s->part_size);
    s->part_buf_q8[S16_P_TILES] = 448; /* the window, then 3/4 of it: the planes' slices */
    s->extra_bytes = si->variant_cpu[v] ? S16_KEY_BYTES : 0;
    s->prepare = prepare;
    s->window = window;
    s->ctx = ctx;
}
