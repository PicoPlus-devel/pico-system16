/*
 * Sega System 16B: the 68000's side of the board, the 315-5195 memory mapper
 * and the frame, after MAME's sega/segas16b.cpp, sega/315_5195.cpp and
 * sega/segaic16_m.cpp (license BSD-3-Clause, copyright-holders Aaron Giles).
 *
 * The 315-5195 sits between the 68000 and everything else. The game
 * programs it through its registers (the low byte of any address nothing
 * else answers): 8 regions, each at a base and of a size it sets (64 KB to
 * 2 MB), which the board wires to (MAME's segas16b_state::memory_mapper):
 *   0  the first ROM (171-5797: 512 KB, others 256 KB)
 *   1  the second ROM (171-5521/5704), or the 171-5797's multiplier,
 *      compare/timer and tile banks
 *   2  the 171-5521/5704's tile banks, or the 171-5797's second
 *      compare/timer
 *   3  the work RAM, 16 KB
 *   4  the sprite RAM, 2 KB
 *   5  the tile RAM, 64 KB, then the text RAM, 4 KB
 *   6  the palette, 4 KB
 *   7  the I/O, 16 KB: the inputs, the DIP switches and the video control
 * The lower region wins where two overlap. The mapper's other registers:
 *   02  b0-1 both set hold the 68000 in reset
 *   03  the sound latch (the sound CPU's interrupt)
 *   04  an interrupt to the 68000 (its level the inverted low 3 bits)
 *   05  1: a word from 00-01 to the address in 0a-0c; 2: a word from the
 *       address in 07-09 into 00-01 (how the 8751 reaches the 68000's memory)
 *   10-1f  the regions' sizes and bases
 *
 * Interrupts: without the 8751, IRQ4 at the start of vblank (held until
 * taken); with it, the 8751 has the vblank on its INT0 and raises the
 * 68000's interrupts through the mapper.
 *
 * The main CPU only writes to the sound board (the latch), so the sound
 * board runs afterwards, from the events of the frame (s16_sound.c). The
 * 8751 and the 68000 reach each other through the mapper, so they run in
 * turn in slices of 1/6000 s (MAME's quantum for them). The frame is split
 * at line 261, where the tilemaps latch their scroll and page registers.
 */
#include "s16_internal.h"

#include "s16_bus.h"
#include "s16_mcu.h"
#include "m68k.h"

s16_t m = {.set = -1};

s16_page_t s16_rd[256];
s16_wpage_t s16_wr[256];
const uint16_t *s16_fetch_page[256];

/* what is not mapped executes as zeros (flash) */
static const uint16_t zero_page[2048];

/* The 4 KB pages of the program ROM kept in SRAM, by their offset in the
 * ROM, in order of how much they are read: the share of the instructions of
 * attract mode and scripted play after the boot (the host harness's
 * --profile). Golden Axe (set 6): 98%; Aurail: 90%; Altered Beast (set 8):
 * 98%; Wonder Boy III: 99.6%; Dynamite Dux: 94%; SDI: 94% (copied from its
 * decrypted opcodes). They were measured with
 * each game's first variant; another variant whose program is laid out
 * differently only runs slower. */
#define NHOT_MAX 8
static const uint8_t hot_pages[S16_SET_COUNT][NHOT_MAX] = {
    [S16_SET_GOLDNAXE] = {3, 4, 12, 11, 1, 2, 10, 24},
    [S16_SET_AURAIL] = {13, 14, 10, 0, 6, 7, 15, 12},
    [S16_SET_ALTBEAST] = {3, 13, 2, 6, 14, 4, 15, 1},
    [S16_SET_WB3] = {0, 7, 6, 4, 5, 3, 2, 10},
    [S16_SET_DDUX] = {0, 34, 28, 17, 32, 5, 6, 4},
    [S16_SET_SDI] = {6, 9, 18, 4, 5, 7, 8, 17},
};
static const uint8_t nhot[S16_SET_COUNT] = {[S16_SET_GOLDNAXE] = 8, [S16_SET_AURAIL] = 8, [S16_SET_ALTBEAST] = 8,
                                            [S16_SET_WB3] = 8, [S16_SET_DDUX] = 8, [S16_SET_SDI] = 8};
static uint16_t *hot_copy[128]; /* by ROM offset / 4 KB: the SRAM copy, or NULL */

#if S16_FRAME_STATS
uint32_t s16_prof[S16_NPROF];
#endif

/* the 68000's cycles of this frame run so far (the last frame's overshoot
 * included) */
static int32_t done;
static int32_t debt;
/* the 68000 held in reset by the mapper, or stalled by the 8751 (MAME's
 * spin_68k_w): its cycles pass without it running */
static uint8_t in_reset;
static int32_t stall;
/* the 68000's interrupt lines (bit n: level n), each held until taken */
static uint8_t irq_lines;

uint32_t S16_HOT(s16_main_cycle_now)(void)
{
    int32_t cycle = done + m68k_cycles_run();
    if (cycle < 0)
        cycle = 0;
    return (uint32_t)cycle;
}

static void S16_HOT(update_irq)(void)
{
    int level = 0;
    for (int l = 7; l > 0; l--)
        if (irq_lines & (1 << l))
        {
            level = l;
            break;
        }
    m68k_set_irq((unsigned)level);
}

/* MAME's HOLD_LINE: a line is released when the CPU takes it */
int S16_HOT(s16_m68k_int_ack)(int level)
{
    irq_lines &= (uint8_t) ~(1 << level);
    update_irq();
    return M68K_INT_ACK_AUTOVECTOR;
}

static void S16_HOT(add_event)(uint8_t kind, uint8_t value)
{
    if (m.nevents >= S16_MAX_EVENTS)
    {
        m.stats.events_dropped++;
        return;
    }
    s16_event_t *e = &m.events[m.nevents++];
    e->cycle = s16_main_cycle_now();
    if (e->cycle >= S16_MAIN_PER_FRAME)
        e->cycle = S16_MAIN_PER_FRAME - 1;
    e->kind = kind;
    e->value = value;
}

/* ---------------------------------------------------------------------------
 * The 315-5195's regions: the page tables
 * ------------------------------------------------------------------------ */

static const uint16_t *rom_words(void)
{
    return (const uint16_t *)m.part[S16_P_MAIN];
}

/* MAME's compute_region and install with mirroring, a 64 KB page at a time:
 * `length` bytes at `offset` of region `index`, mirrored where `mirror` has
 * bits, reached through `base` words (RAM, ROM) or none (a handler). */
static void install(int index, uint32_t offset, uint32_t length, uint32_t mirror, const uint16_t *base,
                    uint32_t base_size, int rtype, int wtype, int writable)
{
    static const uint32_t size_masks[4] = {0x00ffff, 0x01ffff, 0x07ffff, 0x1fffff};
    const uint32_t size_mask = size_masks[m.mapper[0x10 + 2 * index] & 3];
    const uint32_t rbase = ((uint32_t)m.mapper[0x11 + 2 * index] << 16) & ~size_mask;
    const uint32_t mir = mirror & size_mask;
    const uint32_t s0 = offset & size_mask;
    const uint32_t e0 = s0 + (length - 1 < size_mask ? length - 1 : size_mask);
    for (uint32_t wo = 0; wo <= size_mask; wo += 0x10000)
    {
        const uint32_t page = ((rbase + wo) >> 16) & 0xff;
        uint32_t off, mask;
        if (length >= 0x10000)
        {
            const uint32_t w = wo & ~mir;
            if (w < s0 || w > e0)
                continue;
            off = w - s0;
            mask = 0xffff;
        }
        else
        {
            if (((wo & ~mir) & ~0xffffu) != (s0 & ~0xffffu))
                continue;
            off = 0;
            mask = length - 1;
        }
        if (base && off >= base_size)
            continue; /* past the end of the ROM: what was there stays */
        if (rtype >= 0)
        {
            s16_rd[page].type = (uint8_t)rtype;
            s16_rd[page].ptr = base ? base + off / 2 : NULL;
            s16_rd[page].mask = mask;
        }
        if (wtype >= 0)
        {
            s16_wr[page].type = (uint8_t)wtype;
            s16_wr[page].ptr = (base && writable) ? (uint16_t *)(base + off / 2) : NULL;
            s16_wr[page].mask = mask;
        }
    }
}

static void install_rom(int index, uint32_t offset, uint32_t length, uint32_t mirror, uint32_t rgnoffset)
{
    const uint32_t size = m.part_size[S16_P_MAIN];
    if (rgnoffset >= size)
        return;
    install(index, offset, length, mirror, rom_words() + rgnoffset / 2, size - rgnoffset, S16_PG_ROM, S16_PG_NONE, 0);
}

static void install_ram(int index, uint32_t offset, uint32_t length, uint32_t mirror, uint16_t *ram, int type)
{
    install(index, offset, length, mirror, ram, length, type == S16_PG_RAM ? S16_PG_RAM : type,
            type == S16_PG_RAM ? S16_PG_RAM : type, type == S16_PG_RAM);
    if (type != S16_PG_RAM)
    {
        /* the palette: reads straight from RAM, writes through s16.c */
        install(index, offset, length, mirror, ram, length, S16_PG_RAM, -1, 0);
    }
}

/* MAME's segas16b_state::memory_mapper */
static void map_region(int index)
{
    const int board = m.romboard;
    switch (index)
    {
    case 7: /* 16 KB of I/O */
        install(index, 0, 0x4000, 0xffc000, NULL, 0, S16_PG_IO, S16_PG_IO, 0);
        break;
    case 6: /* 4 KB of palette RAM */
        install_ram(index, 0, 0x1000, 0xfff000, m.palram, S16_PG_PALETTE);
        break;
    case 5: /* 64 KB of tile RAM, 4 KB of text RAM */
        install_ram(index, 0, 0x10000, 0xfe0000, m.tileram, S16_PG_RAM);
        install_ram(index, 0x10000, 0x1000, 0xfef000, m.textram, S16_PG_RAM);
        break;
    case 4: /* 2 KB of sprite RAM */
        install_ram(index, 0, 0x800, 0xfff800, m.sprram, S16_PG_RAM);
        break;
    case 3: /* 16 KB of work RAM */
        install_ram(index, 0, sizeof(m.workram), ~(uint32_t)(sizeof(m.workram) - 1), m.workram, S16_PG_RAM);
        break;
    case 2:
        switch (board)
        {
        case S16_ROMBOARD_5358_SMALL:
            install_rom(index, 0, 0x20000, 0xfe0000, 0x20000);
            break;
        case S16_ROMBOARD_5358:
            install_rom(index, 0, 0x20000, 0xfe0000, 0x40000);
            break;
        case S16_ROMBOARD_5521:
        case S16_ROMBOARD_5704:
            install(index, 0, 0x10000, 0xff0000, NULL, 0, -1, S16_PG_5704_BANK, 0);
            break;
        case S16_ROMBOARD_5797:
            install(index, 0, 0x10000, 0xff0000, NULL, 0, S16_PG_5797_CMP2, S16_PG_5797_CMP2, 0);
            break;
        }
        break;
    case 1:
        switch (board)
        {
        case S16_ROMBOARD_5358_SMALL:
            install_rom(index, 0, 0x20000, 0xfe0000, 0x10000);
            break;
        case S16_ROMBOARD_5358:
            install_rom(index, 0, 0x20000, 0xfe0000, 0x20000);
            break;
        case S16_ROMBOARD_5521:
        case S16_ROMBOARD_5704:
            install_rom(index, 0, 0x40000, 0xfc0000, 0x40000);
            break;
        case S16_ROMBOARD_5797:
            install(index, 0, 0x4000, 0xffc000, NULL, 0, S16_PG_5797_MATH, S16_PG_5797_MATH, 0);
            break;
        }
        break;
    case 0:
        switch (board)
        {
        case S16_ROMBOARD_5358_SMALL:
        case S16_ROMBOARD_5358:
            install_rom(index, 0, 0x20000, 0xfe0000, 0);
            break;
        case S16_ROMBOARD_5521:
        case S16_ROMBOARD_5704:
            install_rom(index, 0, 0x40000, 0xfc0000, 0);
            break;
        case S16_ROMBOARD_5797:
            install_rom(index, 0, 0x80000, 0xf80000, 0);
            break;
        }
        break;
    }
}

/* the fetch pages of the first megabyte from the read pages: ROM (or its
 * SRAM copy) and RAM of 4 KB or more; zeros for the rest */
static void rebuild_fetch(void)
{
    const uint16_t *rom = rom_words();
    const uint16_t *ops = (const uint16_t *)m.part[S16_P_OPCODES];
    const uint32_t rom_size = m.part_size[S16_P_MAIN];
    for (int page = 0; page < 16; page++)
    {
        const s16_page_t *p = &s16_rd[page];
        for (int sub = 0; sub < 16; sub++)
        {
            const uint16_t *f = zero_page;
            if (p->ptr && p->mask >= 0xfff)
            {
                f = p->ptr + ((uint32_t)(sub << 12) & p->mask) / 2;
                if (p->type == S16_PG_ROM && f >= rom && f < rom + rom_size / 2)
                {
                    const uint32_t ro = (uint32_t)(f - rom) * 2;
                    if ((ro >> 12) < 128 && hot_copy[ro >> 12])
                        f = hot_copy[ro >> 12];
                    else if (ops)
                        f = ops + ro / 2; /* an FD1089's opcodes */
                }
            }
            s16_fetch_page[page * 16 + sub] = f;
        }
    }
}

/* MAME's sega_315_5195_mapper_device::update_mapping */
static void update_mapping(void)
{
    for (int page = 0; page < 256; page++)
    {
        s16_rd[page].ptr = NULL;
        s16_rd[page].mask = 0xffff;
        s16_rd[page].type = S16_PG_MAPPER;
        s16_wr[page].ptr = NULL;
        s16_wr[page].mask = 0xffff;
        s16_wr[page].type = S16_PG_MAPPER;
    }
    for (int index = 7; index >= 0; index--)
        map_region(index);
    rebuild_fetch();
    m.stats.remaps++;
}

/* ---------------------------------------------------------------------------
 * The 315-5195's registers
 * ------------------------------------------------------------------------ */

static unsigned open_bus(void)
{
    return s16_m68k_fetch16(m68k_get_reg(NULL, M68K_REG_PC));
}

/* A word of the 68000's memory, for the mapper's transfers (register 5). */
static unsigned bus_read16(unsigned a)
{
    return s16_m68k_read16(a & 0xffffff);
}

static void bus_write16(unsigned a, unsigned v)
{
    s16_m68k_write16(a & 0xffffff, v);
}

/* the registers' reads; what is not a register: from the 68000 its open bus,
 * from the 8751 (an 8-bit space) FF */
static uint8_t S16_HOT(mapper_read)(unsigned offset, int mcu)
{
    offset &= 0x1f;
    switch (offset)
    {
    case 0x00:
    case 0x01:
        return m.mapper[offset];
    case 0x02:
        return (m.mapper[0x02] & 3) == 3 ? 0x00 : 0x0f;
    case 0x03:
        s16_mcu_clear_int(); /* MAME's mcu_int_callback(CLEAR_LINE) */
        return 0;            /* from the sound board: not connected */
    }
    return mcu ? 0xff : (uint8_t)open_bus();
}

uint8_t S16_HOT(s16_mapper_read)(unsigned offset)
{
    return mapper_read(offset, 0);
}

uint8_t S16_HOT(s16_mapper_read_mcu)(unsigned offset)
{
    return mapper_read(offset, 1);
}

int S16_HOT(s16_mapper_write)(unsigned offset, uint8_t data)
{
    offset &= 0x1f;
    const uint8_t old = m.mapper[offset];
    int effect = 0;
    m.mapper[offset] = data;
    m.stats.mapper_writes++;
    s16_m68k_changes++;
    switch (offset)
    {
    case 0x02:
        if ((old ^ data) & 3)
        {
            effect = 1;
            const int hold = (data & 3) == 3;
            if (in_reset && !hold)
                m68k_pulse_reset();
            in_reset = (uint8_t)hold;
            if (hold)
                m68k_end_timeslice();
        }
        break;
    case 0x03:
        effect = 1;
        m.to_sound = data;
        add_event(S16_EV_LATCH, data);
        m.stats.latch_writes++;
        break;
    case 0x04:
        if ((data & 7) != 7)
        {
            effect = 1;
            irq_lines = (uint8_t)(1 << (~data & 7));
            update_irq();
            m.stats.main_irqs++;
        }
        break;
    case 0x05:
        if (data == 0x01)
        {
            effect = 1;
            const unsigned addr = ((unsigned)m.mapper[0x0a] << 17) | ((unsigned)m.mapper[0x0b] << 9) |
                                  ((unsigned)m.mapper[0x0c] << 1);
            bus_write16(addr, (unsigned)(m.mapper[0x00] << 8) | m.mapper[0x01]);
        }
        else if (data == 0x02)
        {
            const unsigned addr = ((unsigned)m.mapper[0x07] << 17) | ((unsigned)m.mapper[0x08] << 9) |
                                  ((unsigned)m.mapper[0x09] << 1);
            const unsigned w = bus_read16(addr);
            m.mapper[0x00] = (uint8_t)(w >> 8);
            m.mapper[0x01] = (uint8_t)w;
        }
        break;
    default:
        if (offset >= 0x10 && old != data)
        {
            effect = 1;
            update_mapping();
        }
        break;
    }
    return effect;
}

/* ---------------------------------------------------------------------------
 * The ROM board's chips (171-5797): MAME's 315-5248 and 315-5250
 * ------------------------------------------------------------------------ */

static inline void combine(uint16_t *r, unsigned v, unsigned mask)
{
    *r = (uint16_t)((*r & ~mask) | (v & mask));
}

static void cmp_execute(s16_cmptimer_t *c, int update_history)
{
    const int16_t bound1 = (int16_t)c->regs[0], bound2 = (int16_t)c->regs[1], value = (int16_t)c->regs[2];
    const int16_t min = bound1 < bound2 ? bound1 : bound2, max = bound1 > bound2 ? bound1 : bound2;
    if (value < min)
    {
        c->regs[7] = (uint16_t)min;
        c->regs[3] = 0x8000;
    }
    else if (value > max)
    {
        c->regs[7] = (uint16_t)max;
        c->regs[3] = 0x4000;
    }
    else
    {
        c->regs[7] = (uint16_t)value;
        c->regs[3] = 0x0000;
    }
    if (update_history)
        c->regs[4] |= (uint16_t)((c->regs[3] == 0) << c->bit++);
}

static unsigned cmp_read(s16_cmptimer_t *c, unsigned offset)
{
    switch (offset & 15)
    {
    case 0x0:
    case 0x1:
    case 0x2:
    case 0x3:
    case 0x4:
    case 0x7:
        return c->regs[offset & 15];
    case 0x5:
        return c->regs[1];
    case 0x6:
        return c->regs[2];
    }
    return 0xffff; /* 9, d: the interrupt acknowledge (not connected) */
}

static void cmp_write(s16_cmptimer_t *c, unsigned offset, unsigned v, unsigned mask)
{
    switch (offset & 15)
    {
    case 0x0:
        combine(&c->regs[0], v, mask);
        cmp_execute(c, 0);
        break;
    case 0x1:
        combine(&c->regs[1], v, mask);
        cmp_execute(c, 0);
        break;
    case 0x2:
        combine(&c->regs[2], v, mask);
        cmp_execute(c, 1);
        break;
    case 0x4:
        c->regs[4] = 0;
        c->bit = 0;
        break;
    case 0x6:
        combine(&c->regs[2], v, mask);
        cmp_execute(c, 0);
        break;
    case 0x8:
    case 0xc:
        combine(&c->regs[8], v, mask);
        break;
    case 0xa:
    case 0xe:
        combine(&c->regs[10], v, mask);
        break;
    case 0xb:
    case 0xf:
        c->regs[11] = (uint16_t)(v & 0xff); /* to the sound CPU: not connected */
        break;
    }
}

static unsigned math_read(unsigned offset)
{
    offset &= 0x1fff;
    switch (offset & 0x1800)
    {
    case 0x0000:
    {
        const int32_t p = (int32_t)(int16_t)m.mult_regs[0] * (int16_t)m.mult_regs[1];
        switch (offset & 3)
        {
        case 0:
            return m.mult_regs[0];
        case 1:
            return m.mult_regs[1];
        case 2:
            return (unsigned)((uint32_t)p >> 16);
        default:
            return (unsigned)p & 0xffff;
        }
    }
    case 0x0800:
        return cmp_read(&m.cmp[0], offset);
    }
    return open_bus();
}

static void math_write(unsigned offset, unsigned v, unsigned mask)
{
    offset &= 0x1fff;
    switch (offset & 0x1800)
    {
    case 0x0000:
        combine(&m.mult_regs[offset & 1], v, mask);
        break;
    case 0x0800:
        cmp_write(&m.cmp[0], offset, v, mask);
        break;
    case 0x1000:
        if (mask & 0xff)
            m.tile_bank[offset & 1] = (uint8_t)(v & 7);
        break;
    }
}

/* ---------------------------------------------------------------------------
 * The I/O: MAME's standard_io_r/w
 * ------------------------------------------------------------------------ */

/* a player's port, active low: b0 button 3, b1 button 1, b2 button 2, b4
 * down, b5 up, b6 right, b7 left */
static uint8_t player_port(uint32_t p)
{
    uint8_t v = 0;
    if (p & S16_IN_B3)
        v |= 0x01;
    if (p & S16_IN_B1)
        v |= 0x02;
    if (p & S16_IN_B2)
        v |= 0x04;
    if (p & S16_IN_DOWN)
        v |= 0x10;
    if (p & S16_IN_UP)
        v |= 0x20;
    if (p & S16_IN_RIGHT)
        v |= 0x40;
    if (p & S16_IN_LEFT)
        v |= 0x80;
    return (uint8_t)~v;
}

uint8_t S16_HOT(s16_service_port)(void)
{
    const uint32_t in = m.inputs;
    uint8_t v = 0;
    if (in & S16_IN_COIN1)
        v |= 0x01;
    if (in & S16_IN_COIN2)
        v |= 0x02;
    if (in & S16_IN_SERVICE)
        v |= 0x08;
    if (in & S16_IN_START1)
        v |= 0x10;
    if (in & S16_IN_START2)
        v |= 0x20;
    return (uint8_t)~v;
}

/* SDI (MAME's sdi inputs, sdi_custom_io_r): the joysticks move the ships
 * from the unused port, button 1 shoots (the service port's b6, b7), and
 * the trackballs aim. With a pad: while B (S16_IN_B2) is held, the d-pad
 * moves the crosshair instead of the ship. */
#define SDI_TRACKBALL_STEP 8 /* counts a frame: about 3 pixels */

static void sdi_frame_inputs(void)
{
    for (int p = 0; p < 2; p++)
    {
        const uint32_t in = (m.inputs >> (8 * p)) & 0xff;
        if (!(in & S16_IN_B2))
            continue;
        /* X counts down to the right (MAME's PORT_REVERSE), Y up downwards */
        if (in & S16_IN_RIGHT)
            m.trackball[2 * p] = (uint8_t)(m.trackball[2 * p] - SDI_TRACKBALL_STEP);
        if (in & S16_IN_LEFT)
            m.trackball[2 * p] = (uint8_t)(m.trackball[2 * p] + SDI_TRACKBALL_STEP);
        if (in & S16_IN_DOWN)
            m.trackball[2 * p + 1] = (uint8_t)(m.trackball[2 * p + 1] + SDI_TRACKBALL_STEP);
        if (in & S16_IN_UP)
            m.trackball[2 * p + 1] = (uint8_t)(m.trackball[2 * p + 1] - SDI_TRACKBALL_STEP);
    }
}

static unsigned sdi_io_read(unsigned offset)
{
    if ((offset & 0x1800) == 0x1800)
        return m.trackball[(offset / 2) & 3];
    if ((offset & 0x1800) == 0x0800)
    {
        switch (offset & 3)
        {
        case 0:
        {
            uint8_t v = s16_service_port();
            if (m.inputs & S16_IN_B1)
                v &= (uint8_t)~0x40;
            if (m.inputs & S16_IN_P2(S16_IN_B1))
                v &= (uint8_t)~0x80;
            return v;
        }
        case 2:
        {
            uint8_t v = 0;
            for (int p = 0; p < 2; p++)
            {
                const uint32_t in = (m.inputs >> (8 * p)) & 0xff;
                if (in & S16_IN_B2)
                    continue; /* aiming */
                if (in & S16_IN_DOWN)
                    v |= (uint8_t)(0x01 << (4 * p));
                if (in & S16_IN_UP)
                    v |= (uint8_t)(0x02 << (4 * p));
                if (in & S16_IN_RIGHT)
                    v |= (uint8_t)(0x04 << (4 * p));
                if (in & S16_IN_LEFT)
                    v |= (uint8_t)(0x08 << (4 * p));
            }
            return (uint8_t)~v;
        }
        default:
            return 0xff;
        }
    }
    return 0x10000; /* the standard ports */
}

static unsigned io_read(unsigned offset)
{
    offset &= 0x1fff;
    if (m.set == S16_SET_SDI)
    {
        const unsigned v = sdi_io_read(offset);
        if (v != 0x10000)
            return v;
    }
    switch (offset & 0x1800)
    {
    case 0x0800:
        switch (offset & 3)
        {
        case 0:
            return s16_service_port();
        case 1:
            return player_port(m.inputs & 0x7f);
        case 2:
            return 0xff;
        default:
            return player_port((m.inputs >> 8) & 0x7f);
        }
    case 0x1000:
        return (offset & 1) ? m.dsw[S16_DIP_DSW1] : m.dsw[S16_DIP_DSW2];
    }
    return open_bus();
}

static void io_write(unsigned offset, unsigned v, unsigned mask)
{
    offset &= 0x1fff;
    if ((offset & 0x1800) == 0 && (mask & 0xff))
    {
        /* b6 flip screen (not emulated), b5 display on, b0-3 lamps and
         * counters */
        m.flip = (v & 0x40) ? 1 : 0;
        m.display_enable = (v & 0x20) ? 1 : 0;
    }
}

/* ---------------------------------------------------------------------------
 * The slow side of the bus
 * ------------------------------------------------------------------------ */

static unsigned S16_HOT(read_word)(unsigned a)
{
    switch (s16_rd[a >> 16].type)
    {
    case S16_PG_IO:
        s16_m68k_changes++;
        return io_read((a & 0x3fff) >> 1);
    case S16_PG_5797_MATH:
        return math_read((a & 0x3fff) >> 1);
    case S16_PG_5797_CMP2:
        return cmp_read(&m.cmp[1], (a & 0xffff) >> 1);
    case S16_PG_MAPPER:
        s16_mcu_sync(0);
        return 0xff00 | s16_mapper_read(a >> 1);
    }
    return 0xffff;
}

unsigned S16_HOT(s16_m68k_read16_slow)(unsigned a)
{
    S16_PROF_START(t0);
    const unsigned w = read_word(a);
    S16_PROF_ADD(12, t0);
    return w;
}

unsigned S16_HOT(s16_m68k_read8_slow)(unsigned a)
{
    S16_PROF_START(t0);
    unsigned r;
    if (s16_rd[a >> 16].type == S16_PG_MAPPER)
    {
        s16_mcu_sync(0);
        r = (a & 1) ? s16_mapper_read(a >> 1) : 0xff;
    }
    else
    {
        const unsigned w = read_word(a & ~1u);
        r = (a & 1) ? (w & 0xff) : (w >> 8);
    }
    S16_PROF_ADD(12, t0);
    return r;
}

/* a write of 16 bits or 8 (mask: the byte lanes, 0xff00 the high one) */
static void S16_HOT(write_slow)(unsigned a, unsigned v, unsigned mask)
{
    const s16_wpage_t *w = &s16_wr[a >> 16];
    switch (w->type)
    {
    case S16_PG_PALETTE:
    {
        uint16_t *p = &m.palram[(a & 0xfff) >> 1];
        combine(p, v, mask);
        m.palette_dirty = 1;
        break;
    }
    case S16_PG_IO:
        s16_m68k_changes++;
        io_write((a & 0x3fff) >> 1, v, mask);
        break;
    case S16_PG_5704_BANK:
        if (mask & 0xff)
            m.tile_bank[(a >> 1) & 1] = (uint8_t)(v & 7);
        break;
    case S16_PG_5797_MATH:
        s16_m68k_changes++;
        math_write((a & 0x3fff) >> 1, v, mask);
        break;
    case S16_PG_5797_CMP2:
        s16_m68k_changes++;
        cmp_write(&m.cmp[1], (a & 0xffff) >> 1, v, mask);
        break;
    case S16_PG_MAPPER:
        if (mask & 0xff)
        {
            s16_mcu_sync(1);
            s16_mapper_write(a >> 1, (uint8_t)v);
        }
        break;
    }
}

void S16_HOT(s16_m68k_write16_slow)(unsigned a, unsigned v)
{
    S16_PROF_START(t0);
    write_slow(a, v & 0xffff, 0xffff);
    S16_PROF_ADD(12, t0);
}

void S16_HOT(s16_m68k_write8_slow)(unsigned a, unsigned v)
{
    S16_PROF_START(t0);
    v &= 0xff;
    if (a & 1)
        write_slow(a & ~1u, v, 0x00ff);
    else
        write_slow(a, v << 8, 0xff00);
    S16_PROF_ADD(12, t0);
}

/* ---------------------------------------------------------------------------
 * For the 8751 (s16_mcu.c)
 * ------------------------------------------------------------------------ */

void s16_m68k_stall(int32_t cycles)
{
    stall = cycles;
    m68k_end_timeslice();
}

/* ---------------------------------------------------------------------------
 * Life cycle
 * ------------------------------------------------------------------------ */

void s16_init(s16_fmt_t fmt, int samplerate)
{
    m.fmt = fmt;
    m.samplerate = samplerate;
    m.set = -1;
    for (int p = 0; p < 256; p++)
        s16_fetch_page[p] = zero_page;
    s16_video_init();
}

void *s16_idle_memory(uint32_t *bytes)
{
    *bytes = (uint32_t)sizeof(m);
    return &m;
}

int s16_start(s16_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
              s16_alloc_fn fast, s16_alloc_fn slow)
{
    (void)slow;
    if ((int)set < 0 || set >= S16_SET_COUNT || variant < 0 || variant >= s16_sets[set].nvariants)
        return 0;
    m.set = -1;
    m.fast_bytes = 0;
    for (int p = 0; p < S16_P_COUNT; p++)
    {
        m.part[p] = parts[p];
        m.part_size[p] = part_sizes[p];
    }
    m.romboard = s16_sets[set].variant_board[variant];
    m.has_mcu = s16_sets[set].variant_mcu[variant] == 1 && parts[S16_P_MCU];
    m.wb3_sim = s16_sets[set].variant_mcu[variant] == 2;

    /* the hottest pages of the program ROM, copied into SRAM */
    for (int i = 0; i < 128; i++)
        hot_copy[i] = NULL;
    for (int i = 0; i < nhot[set]; i++)
    {
        const uint32_t ro = (uint32_t)hot_pages[set][i] << 12;
        if (ro + 4096 > part_sizes[S16_P_MAIN])
            continue;
        uint16_t *copy = fast ? (uint16_t *)fast(4096) : NULL;
        if (!copy)
            break;
        /* what the 68000 fetches: an FD1089's opcodes */
        memcpy(copy, (parts[S16_P_OPCODES] ? parts[S16_P_OPCODES] : parts[S16_P_MAIN]) + ro, 4096);
        hot_copy[ro >> 12] = copy;
        m.fast_bytes += 4096;
    }

    uint8_t dips[S16_DIP_PORTS];
    s16_dip_defaults(set, variant, dips);
    s16_set_dips(dips);
    m.set = set;
    m.variant = variant;

    static int cpu_done;
    if (!cpu_done)
    {
        m68k_init();
        m68k_set_cpu_type(M68K_CPU_TYPE_68000);
        cpu_done = 1;
    }
    s16_mcu_start(m.has_mcu ? parts[S16_P_MCU] : NULL, part_sizes[S16_P_MCU]);
    s16_video_scan_tiles();
    s16_sound_start();
    s16_reset();
    return 1;
}

int s16_running(void)
{
    return m.set;
}

uint32_t s16_fast_bytes(void)
{
    return m.fast_bytes;
}

const s16_stats_t *s16_stats(void)
{
    m.stats.main_pc = m68k_get_reg(NULL, M68K_REG_PC);
    m.stats.mcu_pc = s16_mcu_pc();
    extern uint32_t s16_m68k_spins;
    m.stats.m68k_spins = s16_m68k_spins;
    return &m.stats;
}

void s16_set_dips(const uint8_t *ports)
{
    for (int p = 0; p < S16_DIP_PORTS; p++)
        m.dsw[p] = ports[p];
}

void s16_reset(void)
{
    if (m.set < 0)
        return;
    memset(m.workram, 0, sizeof(m.workram));
    memset(m.tileram, 0, sizeof(m.tileram));
    memset(m.textram, 0, sizeof(m.textram));
    memset(m.palram, 0, sizeof(m.palram));
    memset(m.sprram, 0, sizeof(m.sprram));
    memset(m.mapper, 0, sizeof(m.mapper));
    memset(m.mult_regs, 0, sizeof(m.mult_regs));
    memset(m.cmp, 0, sizeof(m.cmp));
    m.to_sound = 0;
    m.tile_bank[0] = 0;
    m.tile_bank[1] = 1;
    m.display_enable = 0;
    m.flip = 0;
    memset(m.latched_page, 0, sizeof(m.latched_page));
    memset(m.latched_xscroll, 0, sizeof(m.latched_xscroll));
    memset(m.latched_yscroll, 0, sizeof(m.latched_yscroll));
    m.palette_dirty = 1;
    m.nevents = 0;
    done = debt = 0;
    in_reset = 0;
    stall = 0;
    irq_lines = 0;
    memset(&m.stats, 0, sizeof(m.stats));
    memset(m.trackball, 0, sizeof(m.trackball));
    update_mapping();
    s16_video_reset();
    s16_mcu_reset();
    m68k_set_irq(0);
    m68k_pulse_reset();
}

/* ---------------------------------------------------------------------------
 * Running
 * ------------------------------------------------------------------------ */

/* The 68000 up to cycle `target` of the frame: held in reset or stalled, its
 * cycles pass without it. */
static void S16_HOT(run_main_to)(int32_t target)
{
    while (done < target)
    {
        int32_t n = target - done;
        if (in_reset)
        {
            done = target;
            break;
        }
        if (stall > 0)
        {
            const int32_t s = stall < n ? stall : n;
            stall -= s;
            done += s;
            continue;
        }
        S16_PROF_START(t0);
        done += m68k_execute(n);
        S16_PROF_ADD(11, t0);
    }
}

/* The 68000 and the 8751 in turn up to cycle `target` of the frame. */
static void S16_HOT(run_to)(int32_t target)
{
    if (!m.has_mcu)
    {
        run_main_to(target);
        return;
    }
    while (done < target)
    {
        int32_t next = done + S16_MCU_SLICE;
        if (next > target)
            next = target;
        run_main_to(next);
        s16_mcu_run_to((uint32_t)done);
    }
}

void S16_HOT(s16_run_frame)(uint32_t inputs)
{
    if (m.set < 0)
        return;
    m.inputs = inputs;
    if (m.set == S16_SET_SDI)
        sdi_frame_inputs();
    m.nevents = 0;
    S16_PROF_START(t0);

    /* the start of vblank: IRQ4 to the 68000, or INT0 to the 8751 */
    s16_mcu_frame_start();
    if (m.has_mcu)
        s16_mcu_set_vblank(1);
    else
    {
        irq_lines |= 1 << 4;
        update_irq();
        m.stats.main_irqs++;
        if (m.wb3_sim)
        {
            /* MAME's wb3_i8751_sim: the sound command the game left in work
             * RAM goes to the sound latch */
            const uint16_t temp = m.workram[0x0008 / 2];
            if (temp & 0x00ff)
            {
                s16_mapper_write(0x03, (uint8_t)(temp >> 8));
                m.workram[0x0008 / 2] = temp & 0xff00;
            }
        }
    }

    done = debt;
    run_to((int32_t)S16_LINE_CYCLES(S16_LATCH_LINE));
    /* line 261: the tilemaps latch their registers; line 0: the end of
     * vblank, one line later */
    s16_video_latch();
    run_to((int32_t)S16_LINE_CYCLES(S16_LATCH_LINE + 1));
    if (m.has_mcu)
        s16_mcu_set_vblank(0);
    run_to(S16_MAIN_PER_FRAME);
    s16_mcu_run_to(S16_MAIN_PER_FRAME);
    debt = done - S16_MAIN_PER_FRAME;
    S16_PROF_ADD(0, t0);
    if (m.nevents > (int)m.stats.max_events)
        m.stats.max_events = (uint32_t)m.nevents;
}

int s16_take_events(const s16_event_t **events)
{
    *events = m.events;
    return m.nevents;
}
