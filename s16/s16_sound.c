/*
 * Sega System 16B: the sound board, after MAME's sega/segas16b.cpp (license
 * BSD-3-Clause, copyright-holders Aaron Giles).
 *
 * Sound CPU (Z80, 5 MHz):
 *   0000-7fff  ROM
 *   8000-dfff  a bank of the uPD7759's data, in the ROM from 0x10000
 *   e800  (r)  the latch the main CPU writes (the read takes its interrupt
 *              back)
 *   f800-ffff  RAM
 *   ports (mirrored every 64):
 *   00-01      YM2151 (its IRQ is not connected)
 *   40  (w)    b7 the uPD7759's /MD inverted (1: slave mode), b6 its /RESET,
 *              the rest the bank (per ROM board)
 *   80         (r) b7 the uPD7759's /BUSY; (w) its data port
 *   c0  (r)    the latch
 * Interrupts: IRQ while the latch holds a value not read yet (the 315-5195's
 * PBF line); NMI when the uPD7759 asks for its next byte (DRQ rising).
 *
 * The Z80 feeds the uPD7759 in slave mode. The chip's steps are timed in its
 * own clock (640 kHz), so the Z80's runs end at them: the step, then its
 * NMI, at the right cycle.
 *
 * The main CPU only ever reaches this board through the latch, so the board
 * runs a frame at a time after the main CPU, from that frame's writes,
 * timestamped in main CPU cycles. That is exact, and lets the board run on
 * core1 a frame behind.
 *
 * The chips are rendered up to the current cycle before each register
 * write. The YM2151's status (the sound program polls its timer flags for
 * its tempo) and the uPD7759's busy flag only change at points the board
 * knows ahead: the next timer overflow (ym2151_status_horizon), a write to
 * the timer registers, a step of the uPD7759. A run of the Z80 starts with
 * the chips rendered up to it and ends at those points, so within a run the
 * flags are what they were at its start: a read needs no rendering, and a
 * loop polling them can be skipped (the Z80's polling loop detector, with
 * the flags as the board's state). MAME's mix without its netlist: the
 * YM2151 at 0.43 (both outputs), the uPD7759 at 0.48, into one speaker.
 *
 * From pico-tmnt's tm_sound.c (from pico-salamander's), with pico-rastan's
 * time model for the Z80.
 */
#include "s16_internal.h"

#include "upd7759.h"
#include "ym2151.h"
#include "z80.h"

#define YM_CLOCK 4000000
#define UPD_CLOCK 640000

/* MAME's levels in Q8 of the chips' own full scale: the YM2151's 16 bits,
 * the uPD7759's 256 (as 16 bits: x 128) */
#define YM_GAIN_Q8 110   /* 0.43 */
#define UPD_GAIN_Q8 15729 /* 0.48 x 128 */

/* the whole mix, in Q8, unless the set has a level of its own
 * (s16_set_info_t.master_q8): 1.4 times MAME's, whose mix peaks at about
 * 22000 in Golden Axe and Wonder Boy III */
#define MASTER_Q8 358

#define MAX_CHUNK 64

/* a uPD7759 clock in Z80 cycles: 5 MHz / 640 kHz = 125/16 */
#define UPD_CYCLES_X16 125

typedef struct
{
    z80_t cpu;
    uint8_t ram[0x800];
    uint8_t latch;
    ym2151_t ym;
    upd7759_t upd;
    const uint8_t *rom; /* the sound CPU's region */
    uint32_t rom_size;

    /* the time: the Z80 is at cycle base - icount of the frame */
    int32_t base;
    /* the uPD7759's next step, in Z80 cycles x 16 of the frame */
    int32_t upd_due16;
    /* the run's end where the YM2151's status changes: a read past it (an
     * instruction that started before) brings the chip up to it first */
    int32_t horizon;

    /* the frame being made */
    int16_t *out; /* stereo, interleaved */
    int nout, pos;
    int32_t master_q8; /* the set's level */
} sound_t;

static sound_t snd;

/* The host harness's choice of what is heard (--only): bit 0 the YM2151,
 * bit 1 the uPD7759. */
int s16_snd_mask = 3;

/* The host harness's level for every set (--master), 0: the sets' own. */
int s16_master_override;

/* The host harness's check (--sndref): the chips rendered at every read and
 * no run ended at the status's horizon, for comparing. */
int s16_snd_ref;

/* The host harness's log of the YM2151's writes (--ymlog); NULL on the board. */
void (*s16_ym_log)(int a0, uint8_t value, int sample);
/* and of the uPD7759's (a0 2: the control, 3: the port), in Z80 cycles */
void (*s16_upd_log)(int a0, uint8_t value, int sample);

/* ---------------------------------------------------------------------------
 * Audio
 * ------------------------------------------------------------------------ */

static inline int16_t S16_HOT(clamp16)(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

/* Renders the chips up to sample `upto` of the frame. */
static void S16_HOT(render_upto)(int upto)
{
    if (upto > snd.nout)
        upto = snd.nout;
    while (snd.pos < upto)
    {
        int n = upto - snd.pos;
        if (n > MAX_CHUNK)
            n = MAX_CHUNK;
        int32_t l[MAX_CHUNK], r[MAX_CHUNK], u[MAX_CHUNK];
        for (int i = 0; i < n; i++)
            l[i] = r[i] = u[i] = 0;
        S16_PROF_START(t0);
        ym2151_render(&snd.ym, l, r, n);
        S16_PROF_ADD(2, t0);
        S16_PROF_START(t1);
        upd7759_render(&snd.upd, u, n);
        S16_PROF_ADD(3, t1);
        const int gy = (s16_snd_mask & 1) ? YM_GAIN_Q8 : 0;
        const int gu = (s16_snd_mask & 2) ? UPD_GAIN_Q8 : 0;
        int16_t *out = snd.out + 2 * snd.pos;
        for (int i = 0; i < n; i++)
        {
            const int32_t mix = (l[i] + r[i]) * gy + u[i] * gu;
            const int16_t v = clamp16((int32_t)(((int64_t)mix * snd.master_q8) >> 16));
            out[2 * i] = v;
            out[2 * i + 1] = v;
        }
        snd.pos += n;
    }
}

static inline int32_t S16_HOT(now)(void)
{
    return snd.base - snd.cpu.icount;
}

/* The sample of the frame at Z80 cycle t. */
static inline int S16_HOT(sample_at)(int32_t t)
{
    if (t < 0)
        t = 0;
    /* 83264 * 735 fits in 32 bits: no 64-bit division (in flash) */
    return (int)(((uint32_t)t * (uint32_t)snd.nout) / S16_SOUND_PER_FRAME);
}

static inline int S16_HOT(sample_now)(void)
{
    return sample_at(now());
}

/* Ends the Z80's run at cycle t (when it is to end later). */
static void S16_HOT(stop_run)(int32_t t)
{
    const int32_t cut = snd.base - t;
    if (cut > 0)
    {
        snd.cpu.icount -= cut;
        snd.base = t;
    }
}

/* The uPD7759's timer set again after a step or a start. */
static void S16_HOT(upd_schedule)(int32_t from16)
{
    if (!snd.upd.timer_on)
        return;
    snd.upd_due16 = from16 + snd.upd.timer_clocks * UPD_CYCLES_X16;
    stop_run((snd.upd_due16 + 15) >> 4);
}

/* ---------------------------------------------------------------------------
 * Sound CPU memory
 * ------------------------------------------------------------------------ */

static void S16_HOT(set_bank)(uint8_t data)
{
    const int32_t size = (int32_t)snd.rom_size - 0x10000;
    if (size <= 0)
        return;
    uint32_t bankoffs = 0;
    switch (m.romboard)
    {
    case S16_ROMBOARD_5358:
    case S16_ROMBOARD_5358_SMALL:
        if (!(data & 0x04))
            bankoffs = 0x00000;
        if (!(data & 0x08))
            bankoffs = 0x10000;
        if (!(data & 0x10))
            bankoffs = 0x20000;
        if (!(data & 0x20))
            bankoffs = 0x30000;
        bankoffs += (data & 0x03) * 0x4000;
        break;
    case S16_ROMBOARD_5521:
    case S16_ROMBOARD_5704:
        bankoffs = ((data & 0x08) >> 3) * 0x20000;
        bankoffs += (data & 0x07) * 0x4000;
        break;
    case S16_ROMBOARD_5797:
        bankoffs = ((data & 0x08) >> 3) * 0x40000;
        bankoffs += ((data & 0x10) >> 4) * 0x20000;
        bankoffs += (data & 0x07) * 0x04000;
        break;
    }
    const uint8_t *bank = snd.rom + 0x10000 + (bankoffs % (uint32_t)size);
    const uint8_t *end = snd.rom + snd.rom_size;
    for (int p = 0; p < 0x60; p++)
    {
        const uint8_t *pg = bank + p * 256;
        snd.cpu.rd_page[0x80 + p] = pg + 256 <= end ? pg : NULL;
    }
}

/* the latch: its read takes the interrupt back (MAME's pread) */
static uint8_t S16_HOT(latch_read)(void)
{
    z80_set_irq_line(&snd.cpu, 0);
    return snd.latch;
}

static uint8_t S16_HOT(s_read)(z80_t *cpu, uint16_t addr)
{
    (void)cpu;
    if (addr == 0xe800)
        return latch_read();
    return 0xff; /* the bank past the ROM's end, and what is not mapped */
}

static void S16_HOT(s_write)(z80_t *cpu, uint16_t addr, uint8_t value)
{
    (void)cpu;
    (void)addr;
    (void)value; /* only the RAM is written (through the pages) */
}

/* The flags read are those of the run's start (see the top). */
static uint8_t S16_HOT(s_in)(z80_t *cpu, uint16_t port)
{
    (void)cpu;
    switch (port & 0xc0)
    {
    case 0x00:
        if (now() >= snd.horizon || s16_snd_ref)
            render_upto(sample_now());
        return ym2151_read(&snd.ym, port & 1);
    case 0x80:
        if (s16_snd_ref)
            render_upto(sample_now());
        return (uint8_t)(upd7759_busy_r(&snd.upd) << 7);
    case 0xc0:
        return latch_read();
    }
    return 0xff;
}

static void S16_HOT(s_out)(z80_t *cpu, uint16_t port, uint8_t value)
{
    (void)cpu;
    switch (port & 0xc0)
    {
    case 0x00:
    {
        const int t = sample_now();
        if (port & 1)
        {
            render_upto(t); /* a register: up to now with the old value */
            if (snd.ym.lastreg == 0x08)
                m.stats.ym_keyons++;
        }
        if (s16_ym_log)
            s16_ym_log(port & 1, value, t);
        ym2151_write(&snd.ym, port & 1, value);
        /* the timers and their flags: the status's horizon changes */
        if ((port & 1) && snd.ym.lastreg >= 0x10 && snd.ym.lastreg <= 0x14)
            stop_run(now());
        break;
    }
    case 0x40:
    {
        /* MAME's upd7759_control_w: /MD before /RESET, so that /MD falling
         * with /RESET low starts nothing */
        render_upto(sample_now());
        if (s16_upd_log)
            s16_upd_log(2, value, now());
        const uint8_t was_on = snd.upd.timer_on;
        upd7759_md_w(&snd.upd, !(value & 0x80));
        upd7759_reset_w(&snd.upd, (value >> 6) & 1);
        if (snd.upd.timer_on && !was_on)
            upd_schedule(now() * 16);
        set_bank(value);
        break;
    }
    case 0x80:
        render_upto(sample_now());
        if (s16_upd_log)
            s16_upd_log(3, value, now());
        upd7759_port_w(&snd.upd, value);
        m.stats.upd_bytes++;
        break;
    }
}

/* What a polling loop could see of the board but its memory: the flags. */
static uint64_t S16_HOT(spin_state)(void)
{
    return (uint64_t)snd.ym.status | ((uint64_t)upd7759_busy_r(&snd.upd) << 8);
}

/* ---------------------------------------------------------------------------
 * Life cycle
 * ------------------------------------------------------------------------ */

void s16_sound_start(void)
{
    snd.rom = m.part[S16_P_SOUND];
    snd.rom_size = m.part_size[S16_P_SOUND];
    snd.master_q8 = s16_sets[m.set].master_q8 ? s16_sets[m.set].master_q8 : MASTER_Q8;
    if (s16_master_override)
        snd.master_q8 = s16_master_override;
    ym2151_init(&snd.ym, YM_CLOCK, (uint32_t)m.samplerate);
    upd7759_init(&snd.upd, NULL, 1, UPD_CLOCK, (uint32_t)m.samplerate);
    s16_sound_reset();
}

void s16_sound_reset(void)
{
    z80_t *cpu = &snd.cpu;
    memset(snd.ram, 0, sizeof(snd.ram));
    snd.latch = 0;
    z80_init(cpu);
    z80_reset(cpu);
    for (int p = 0; p < 256; p++)
    {
        cpu->rd_page[p] = NULL;
        cpu->wr_page[p] = NULL;
    }
    for (int p = 0; p < 0x80; p++)
        cpu->rd_page[p] = snd.rom + p * 256;
    for (int p = 0; p < 8; p++)
        cpu->rd_page[0xf8 + p] = cpu->wr_page[0xf8 + p] = snd.ram + p * 256;
    cpu->read = s_read;
    cpu->write = s_write;
    cpu->in = s_in;
    cpu->out = s_out;
    cpu->spin_state = spin_state;
    ym2151_reset(&snd.ym);
    upd7759_init(&snd.upd, NULL, 1, UPD_CLOCK, (uint32_t)m.samplerate);
    snd.base = 0;
    snd.upd_due16 = 0;
    set_bank(0); /* MAME's machine_reset: the bank at the start of the data */
    for (int p = 0; p < 0x60; p++)
        cpu->rd_page[0x80 + p] =
            snd.rom_size > 0x10000 + (uint32_t)(p + 1) * 256 ? snd.rom + 0x10000 + p * 256 : NULL;
}

/* ---------------------------------------------------------------------------
 * A frame
 * ------------------------------------------------------------------------ */

/* Runs the sound CPU up to cycle `end` of the frame, stopping for the
 * uPD7759's steps. */
static void S16_HOT(run_to)(int32_t end)
{
    z80_t *cpu = &snd.cpu;
    while (now() < end)
    {
        int32_t stop = end;
        if (snd.upd.timer_on)
        {
            const int32_t due = (snd.upd_due16 + 15) >> 4;
            if (due < stop)
                stop = due;
        }
        if (now() < stop)
        {
            /* the chips up to the run's start; the run ends where the
             * YM2151's status would change */
            render_upto(sample_now());
            const int h = ym2151_status_horizon(&snd.ym);
            snd.horizon = INT32_MAX;
            if (h >= 0 && h <= snd.nout && !s16_snd_ref)
            {
                const uint32_t s_h = (uint32_t)(snd.pos + h);
                const int32_t t_h =
                    (int32_t)((s_h * (uint32_t)S16_SOUND_PER_FRAME + (uint32_t)snd.nout - 1) / (uint32_t)snd.nout);
                snd.horizon = t_h;
                if (t_h < stop)
                    stop = t_h > now() ? t_h : now() + 1;
            }
        }
        if (now() < stop)
        {
            if (z80_waiting(cpu))
            {
                /* halted with nothing to wake it: the time passes */
                snd.base = stop;
                cpu->icount = 0;
            }
            else
            {
                const int32_t delta = stop - snd.base;
                snd.base = stop;
                z80_run(cpu, delta);
            }
        }
        /* the uPD7759's steps that are due */
        while (snd.upd.timer_on && ((snd.upd_due16 + 15) >> 4) <= now())
        {
            render_upto(sample_at(snd.upd_due16 >> 4));
            const int32_t at16 = snd.upd_due16;
            if (upd7759_slave_step(&snd.upd))
            {
                z80_set_nmi_line(cpu, 1);
                z80_set_nmi_line(cpu, 0);
                z80_spin_break(cpu);
            }
            if (snd.upd.timer_on)
                snd.upd_due16 = at16 + snd.upd.timer_clocks * UPD_CYCLES_X16;
        }
    }
}

/* A main CPU cycle of the frame as a sound CPU cycle: half. */
static inline int32_t S16_HOT(sound_cycle)(uint32_t main_cycle)
{
    return (int32_t)(main_cycle >> 1);
}

void S16_HOT(s16_sound_frame)(const s16_event_t *events, int nevents, int16_t *audio, int n)
{
    for (int i = 0; i < 2 * n; i++)
        audio[i] = 0;
    if (m.set < 0)
        return;
    snd.out = audio;
    snd.nout = n;
    snd.pos = 0;

    S16_PROF_START(t0);
    for (int ev = 0; ev < nevents; ev++)
    {
        run_to(sound_cycle(events[ev].cycle));
        const s16_event_t *e = &events[ev];
        if (e->kind == S16_EV_LATCH)
        {
            snd.latch = e->value;
            z80_set_irq_line(&snd.cpu, 1);
            m.stats.sound_irqs++;
        }
        z80_spin_break(&snd.cpu);
    }
    run_to(S16_SOUND_PER_FRAME);
    render_upto(n);
    /* the next frame's time starts here: the overshoot carried */
    snd.base -= S16_SOUND_PER_FRAME;
    snd.upd_due16 -= S16_SOUND_PER_FRAME * 16;
    S16_PROF_ADD(1, t0); /* the whole board, the chips (2, 3) included */
    m.stats.sound_pc = snd.cpu.pc.w;
    m.stats.z80_spins = snd.cpu.spins;
}
