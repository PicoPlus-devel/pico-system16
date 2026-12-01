/*
 * The flash store: a set's data built in flash, for boards without PSRAM.
 *
 * The machine's data (s16_part_t, 1.1 to 3.9 MB) does not fit in SRAM. On a
 * board without PSRAM it is built in flash once, from the ROM set on the
 * card, a window at a time (s16_load_window), and the machine then runs from
 * it as it does from PSRAM. One set at a time: another set's copy replaces
 * it. The design is pico-cps1's flash part (main.cpp: writeFlashPart).
 *
 *   0x0000  header (a 4 KB sector, written last): magic, layout, the set,
 *           the variant, where each part is and its size, the CRC of the
 *           set's files and of the data
 *   0x1000  the parts in s16_part_t order, each from a 4 KB boundary
 *
 * The core's: plain C, no Pico dependencies (the host harness tests it with
 * a flash of its own). The board gives the flash's functions.
 */
#ifndef S16_STORE_H
#define S16_STORE_H

#include <stdint.h>

#include "s16.h"

#ifdef __cplusplus
extern "C" {
#endif

#define S16_STORE_HEADER 4096
#define S16_STORE_BLOCK 65536   /* erased at a time; a slot starts on one */
#define S16_STORE_WINDOW 0x10000 /* the window buffer (TILES use half, and the planes after it) */
#define S16_STORE_PIECE 4096    /* programmed at a time */

typedef struct
{
    const uint8_t *base; /* the slot as the CPU reads it (XIP), on a block */
    uint32_t offset;     /* the slot's offset in flash */
    uint32_t room;       /* the bytes the slot may take */
    void *ctx;
    /* len a multiple of S16_STORE_BLOCK, ofs on one */
    void (*erase)(void *ctx, uint32_t ofs, uint32_t len);
    /* whole 256-byte pages, from SRAM */
    void (*program)(void *ctx, uint32_t ofs, const uint8_t *data, uint32_t len);
    /* after the writes, before the slot is read: NULL for none */
    void (*sync)(void *ctx);
    /* between the steps of a copy (the USB host's task, the progress screen):
     * NULL for none */
    void (*step)(void *ctx, uint32_t done, uint32_t total);
} s16_flash_t;

/* What a copy works in: a window of S16_STORE_WINDOW bytes, the key
 * (S16_KEY_BYTES), where the files are, and the stream's buffers. */
typedef struct
{
    uint8_t *window;
    uint8_t *key;
    s16_locs_t *locs;
    s16_stream_t stream;
} s16_store_mem_t;

typedef enum
{
    S16_STORE_OK = 0,
    S16_STORE_NOROOM, /* the set needs more than the slot's room */
    S16_STORE_FILES,  /* its files could not be found or read */
    S16_STORE_VERIFY  /* what was written does not read back */
} s16_store_result_t;

/* The bytes a variant's copy takes, header included, a whole number of
 * blocks. */
uint32_t s16_store_need(s16_set_id_t set, int v);

/* Whether the slot holds the variant, whole (header and the data's CRC). */
int s16_store_valid(const s16_flash_t *fl, s16_set_id_t set, int v);

/* The set and variant the slot's header names, or 0 when it names none
 * (the data is not checked: s16_store_valid). */
int s16_store_holds(const s16_flash_t *fl, s16_set_id_t *set, int *v);

/* The parts in the slot, as s16_start takes them. */
void s16_store_parts(const s16_flash_t *fl, s16_set_id_t set, int v, const uint8_t **parts, uint32_t *sizes);

/* Copies the variant from dir into the slot (s16_store_result_t). */
int s16_store_write(const s16_flash_t *fl, s16_set_id_t set, int v, const s16_io_t *io, const char *dir,
                    s16_store_mem_t *mem);

#ifdef __cplusplus
}
#endif

#endif
