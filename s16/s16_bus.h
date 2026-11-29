/*
 * The 68000's bus: what Musashi reads and writes, inline, through the page
 * tables the 315-5195 memory mapper's programming makes (s16.c). Included by
 * m68kconf.h, so every file of Musashi sees it.
 *
 *   - s16_rd and s16_wr: a page of 64 KB each, with a pointer to the words
 *     it reaches (ROM, RAM, with its mirroring as an address mask), or NULL
 *     where the slow side of s16.c answers (the mapper's registers, the
 *     palette, the I/O, the ROM board's chips, writes to ROM).
 *   - s16_fetch_page: for instruction fetches in the first megabyte (where
 *     the games put their ROM), a page of 4 KB each: the ROM (its pages read
 *     most copied into SRAM), the RAM, a page of zeros for the rest. Above
 *     it, fetches go through s16_rd.
 * The memory is 16-bit words in the host's byte order, so a byte at address
 * A is at byte A ^ 1 of its word (both the host and the board are
 * little-endian).
 *
 * From pico-tmnt's tm_bus.h (from pico-rastan's and pico-salamander's).
 */
#ifndef S16_BUS_H
#define S16_BUS_H

#include <stdint.h>

#include "s16_internal.h"

extern s16_page_t s16_rd[256];
extern s16_wpage_t s16_wr[256];
extern const uint16_t *s16_fetch_page[256];

/* musashi/m68kcpu.c: for the polling loop detector, the I/O changes and the
 * words of RAM written since its last check, with what they held then */
extern uint32_t s16_m68k_changes;
typedef struct
{
    uint16_t *p[16];
    uint16_t old[16];
    uint8_t n, overflow;
} s16_m68k_wlog_t;
extern s16_m68k_wlog_t s16_m68k_wlog;

/* a word about to change */
static inline void s16_m68k_log(uint16_t *p)
{
    if (s16_m68k_wlog.overflow)
        return;
    for (int i = 0; i < s16_m68k_wlog.n; i++)
        if (s16_m68k_wlog.p[i] == p)
            return;
    if (s16_m68k_wlog.n == 16)
    {
        s16_m68k_wlog.overflow = 1;
        return;
    }
    s16_m68k_wlog.p[s16_m68k_wlog.n] = p;
    s16_m68k_wlog.old[s16_m68k_wlog.n++] = *p;
}

/* s16.c: the interrupt acknowledge, and the slow side of the bus */
int s16_m68k_int_ack(int level);
unsigned s16_m68k_read16_slow(unsigned a);
unsigned s16_m68k_read8_slow(unsigned a);
void s16_m68k_write16_slow(unsigned a, unsigned v);
void s16_m68k_write8_slow(unsigned a, unsigned v);

static inline unsigned s16_m68k_fetch16(unsigned a)
{
    a &= 0xffffff;
    if (a < 0x100000)
        return s16_fetch_page[a >> 12][(a & 0xfff) >> 1];
    const s16_page_t *p = &s16_rd[a >> 16];
    return p->ptr ? p->ptr[(a & p->mask) >> 1] : 0;
}

static inline unsigned s16_m68k_fetch32(unsigned a)
{
    return (s16_m68k_fetch16(a) << 16) | s16_m68k_fetch16(a + 2);
}

static inline unsigned s16_m68k_read16(unsigned a)
{
    const s16_page_t *p = &s16_rd[(a >> 16) & 0xff];
    if (p->ptr)
        return p->ptr[(a & p->mask) >> 1];
    return s16_m68k_read16_slow(a & 0xffffff);
}

static inline unsigned s16_m68k_read8(unsigned a)
{
    const s16_page_t *p = &s16_rd[(a >> 16) & 0xff];
    if (p->ptr)
        return ((const uint8_t *)p->ptr)[(a & p->mask) ^ 1];
    return s16_m68k_read8_slow(a & 0xffffff);
}

static inline unsigned s16_m68k_read32(unsigned a)
{
    return (s16_m68k_read16(a) << 16) | s16_m68k_read16(a + 2);
}

static inline void s16_m68k_write16(unsigned a, unsigned v)
{
    const s16_wpage_t *w = &s16_wr[(a >> 16) & 0xff];
    if (w->ptr)
    {
        uint16_t *p = &w->ptr[(a & w->mask) >> 1];
        if (*p != (uint16_t)v)
        {
            s16_m68k_log(p);
            *p = (uint16_t)v;
        }
        return;
    }
    s16_m68k_write16_slow(a & 0xffffff, v);
}

static inline void s16_m68k_write8(unsigned a, unsigned v)
{
    const s16_wpage_t *w = &s16_wr[(a >> 16) & 0xff];
    if (w->ptr)
    {
        uint16_t *p = &w->ptr[(a & w->mask) >> 1];
        uint8_t *b = &((uint8_t *)p)[(a & 1) ^ 1];
        if (*b != (uint8_t)v)
        {
            s16_m68k_log(p);
            *b = (uint8_t)v;
        }
        return;
    }
    s16_m68k_write8_slow(a & 0xffffff, v);
}

static inline void s16_m68k_write32(unsigned a, unsigned v)
{
    s16_m68k_write16(a, v >> 16);
    s16_m68k_write16(a + 2, v & 0xffff);
}

#endif
