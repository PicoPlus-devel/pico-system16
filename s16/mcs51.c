// license:BSD-3-Clause
// copyright-holders:Steve Ellenoff, Manuel Abadia, Couriersud
/*
 * Intel MCS-51 (8051/8751) CPU core, ported from MAME's
 * src/devices/cpu/mcs51/i8051.cpp and mcs51ops.cpp (commit ea0662de). See
 * mcs51.h. Function names follow MAME's; MAME's comments are kept where
 * they explain something.
 *
 * The one change in structure: MAME advances the timers and the serial port
 * one machine cycle at a time (burn_cycles()). Here an instruction's cycles
 * are taken at once when that cannot differ, i.e. when no timer overflows in
 * them and the serial port has nothing to do on the machine-cycle clock
 * (burn_fast()); otherwise MAME's per-cycle loop runs. Build with
 * MCS51_NO_FAST_BURN to always run MAME's loop.
 *
 * pico-system16 adds two skips of wait loops to mcs51_run() (both exact; off
 * with MCS51_NO_IDLE_SKIP, the second alone with MCS51_NO_LOOP_SKIP): a loop
 * of one instruction (idle_skip) and a longer one that the board helps with
 * (loop_check).
 */
#include "s16_port.h" /* S16_HOT, S16_RODATA on the board */
#include "mcs51.h"

#include <stddef.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;

#define BIT(x, n) (((x) >> (n)) & 1)

/* vectors */
enum
{
    V_RESET = 0x000, /* power on address */
    V_IE0 = 0x003,   /* External Interrupt 0 */
    V_TF0 = 0x00b,   /* Timer 0 Overflow */
    V_IE1 = 0x013,   /* External Interrupt 1 */
    V_TF1 = 0x01b,   /* Timer 1 Overflow */
    V_RITI = 0x023   /* Serial Receive/Transmit */
};

enum
{
    SIO_IDLE,
    SIO_START_LE,
    SIO_START,
    SIO_DATA0,
    SIO_DATA1,
    SIO_DATA2,
    SIO_DATA3,
    SIO_DATA4,
    SIO_DATA5,
    SIO_DATA6,
    SIO_DATA7,
    SIO_DATA8,
    SIO_STOP
};

/* PSW */
#define PSW_CY 7
#define PSW_AC 6
#define PSW_OV 2
/* IE */
#define IE_A 7
/* TCON */
#define TCON_TF1 7
#define TCON_TR1 6
#define TCON_TF0 5
#define TCON_TR0 4
#define TCON_IE1 3
#define TCON_IT1 2
#define TCON_IE0 1
#define TCON_IT0 0
/* SCON */
#define SCON_SM0 7
#define SCON_SM1 6
#define SCON_SM2 5
#define SCON_REN 4
#define SCON_TB8 3
#define SCON_RB8 2
#define SCON_TI 1
#define SCON_RI 0
/* TMOD */
#define TMOD_GATE1 7
#define TMOD_CT1 6
#define TMOD_M1_1 5
#define TMOD_M1_0 4
#define TMOD_GATE0 3
#define TMOD_CT0 2
#define TMOD_M0_1 1
#define TMOD_M0_0 0
/* PCON */
#define PCON_SMOD 7

#define SET_BIT(reg, bit, state) ((reg) = (u8)((state) ? ((reg) | (1u << (bit))) : ((reg) & ~(1u << (bit)))))

#define set_cy(s) SET_BIT(cpu->psw, PSW_CY, s)
#define set_ac(s) SET_BIT(cpu->psw, PSW_AC, s)
#define set_ov(s) SET_BIT(cpu->psw, PSW_OV, s)
#define set_tf1(s) SET_BIT(cpu->tcon, TCON_TF1, s)
#define set_tf0(s) SET_BIT(cpu->tcon, TCON_TF0, s)
#define set_ie1(s) SET_BIT(cpu->tcon, TCON_IE1, s)
#define set_ie0(s) SET_BIT(cpu->tcon, TCON_IE0, s)
#define set_rb8(s) SET_BIT(cpu->scon, SCON_RB8, s)
#define set_ti(s) SET_BIT(cpu->scon, SCON_TI, s)
#define set_ri(s) SET_BIT(cpu->scon, SCON_RI, s)

#define MCS51_INLINE static inline __attribute__((always_inline))

/* # of machine cycles each opcode requires */
static S16_RODATA const u8 mcs51_cycles[256] = {
    1, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, //
    2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 1, 2, 4, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, //
    2, 2, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, //
    2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 1, 1, 1, 2, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, //
    2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, //
    2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1  //
};

static S16_RODATA const u8 parity_value[256] = {
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, //
    0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0  //
};

/* ---------------------------------------------------------------------------
 * Memory spaces
 * ------------------------------------------------------------------------ */

/* program space: the ROM, then unmapped (0); addresses wrap at 64 KB */
MCS51_INLINE u8 prog_r(const mcs51_t *cpu, u32 addr)
{
    addr &= 0xffff;
    return addr < cpu->rom_size ? cpu->rom[addr] : 0;
}

#define ROP() prog_r(cpu, cpu->pc++)

/* idata space: 128 bytes of RAM, 0x80-0xFF unmapped on the 8751 */
MCS51_INLINE u8 idata_r(const mcs51_t *cpu, u8 a)
{
    return a < 0x80 ? cpu->iram[a] : 0;
}

MCS51_INLINE void idata_w(mcs51_t *cpu, u8 a, u8 d)
{
    if (a < 0x80)
        cpu->iram[a] = d;
}

MCS51_INLINE u8 xdata_r(mcs51_t *cpu, u16 a)
{
    return cpu->xdata_r ? cpu->xdata_r(cpu->user, a) : 0;
}

MCS51_INLINE void xdata_w(mcs51_t *cpu, u16 a, u8 d)
{
    if (cpu->xdata_w)
        cpu->xdata_w(cpu->user, a, d);
}

MCS51_INLINE u8 port_in(mcs51_t *cpu, int port)
{
    return cpu->port_r ? cpu->port_r(cpu->user, port) : 0xff;
}

MCS51_INLINE void port_out(mcs51_t *cpu, int port, u8 d)
{
    if (cpu->port_w)
        cpu->port_w(cpu->user, port, d);
}

/* ---------------------------------------------------------------------------
 * SFRs
 * ------------------------------------------------------------------------ */

MCS51_INLINE void acc_w(mcs51_t *cpu, u8 data)
{
    cpu->acc = data;
    cpu->psw = (u8)((cpu->psw & 0xfe) | parity_value[data]);
}

/* priority of interrupt source i: IP bit i (no IPH on the 8051) */
#define IRQ_PRIO(cpu, i) (((cpu)->ip >> (i)) & 1)

static u8 S16_HOT(p3_r)(mcs51_t *cpu)
{
    if (cpu->rwm)
        return cpu->p3;
    u8 v = (u8)((cpu->p3 | cpu->forced_inputs[3]) & port_in(cpu, 3));
    const u32 ls = cpu->last_line_state;
    if (BIT(ls, MCS51_INT0_LINE))
        v &= ~4;
    if (BIT(ls, MCS51_INT1_LINE))
        v &= ~8;
    if (BIT(ls, MCS51_T0_LINE))
        v &= ~0x10;
    if (BIT(ls, MCS51_T1_LINE))
        v &= ~0x20;
    return v;
}

static void S16_HOT(p3_w)(mcs51_t *cpu, u8 data)
{
    cpu->p3 = data;
    /* P3.1 = SFR(P3) & TxD */
    if (!cpu->uart.txd)
        port_out(cpu, 3, cpu->p3 & ~0x02);
    else
        port_out(cpu, 3, cpu->p3);
}

static void S16_HOT(scon_w)(mcs51_t *cpu, u8 data)
{
    u8 old = cpu->scon;
    cpu->scon = data;
    if (!BIT(old, 4) && BIT(cpu->scon, 4))
        cpu->uart.rxbit = SIO_IDLE; /* rx enabled (mode 0 serial input is not emulated) */
}

static u8 S16_HOT(sfr_r)(mcs51_t *cpu, u8 a)
{
    switch (a)
    {
    case 0x80: return cpu->rwm ? cpu->p0 : (u8)((cpu->p0 | cpu->forced_inputs[0]) & port_in(cpu, 0));
    case 0x81: return cpu->sp;
    case 0x82: return (u8)cpu->dptr;
    case 0x83: return (u8)(cpu->dptr >> 8);
    case 0x87: return cpu->pcon;
    case 0x88: return cpu->tcon;
    case 0x89: return cpu->tmod;
    case 0x8a: return cpu->tl0;
    case 0x8b: return cpu->tl1;
    case 0x8c: return cpu->th0;
    case 0x8d: return cpu->th1;
    case 0x90: return cpu->rwm ? cpu->p1 : (u8)((cpu->p1 | cpu->forced_inputs[1]) & port_in(cpu, 1));
    case 0x98: return cpu->scon;
    case 0x99: return cpu->sbuf;
    case 0xa0: return cpu->rwm ? cpu->p2 : (u8)((cpu->p2 | cpu->forced_inputs[2]) & port_in(cpu, 2));
    case 0xa8: return cpu->ie;
    case 0xb0: return p3_r(cpu);
    case 0xb8: return cpu->ip;
    case 0xd0: return cpu->psw;
    case 0xe0: return cpu->acc;
    case 0xf0: return cpu->b;
    default: return 0; /* unmapped */
    }
}

static void S16_HOT(sfr_w)(mcs51_t *cpu, u8 a, u8 data)
{
    switch (a)
    {
    case 0x80: cpu->p0 = data; port_out(cpu, 0, data); break;
    case 0x81: cpu->sp = data; break;
    case 0x82: cpu->dptr = (u16)((cpu->dptr & 0xff00) | data); break;
    case 0x83: cpu->dptr = (u16)((cpu->dptr & 0x00ff) | (data << 8)); break;
    case 0x87: cpu->pcon = data; break;
    case 0x88: cpu->tcon = data; break;
    case 0x89: cpu->tmod = data; break;
    case 0x8a: cpu->tl0 = data; break;
    case 0x8b: cpu->tl1 = data; break;
    case 0x8c: cpu->th0 = data; break;
    case 0x8d: cpu->th1 = data; break;
    case 0x90: cpu->p1 = data; port_out(cpu, 1, data); break;
    case 0x98: scon_w(cpu, data); break;
    case 0x99:
        /* SBUF is two registers: writes load the transmitter, reads the receive buffer */
        cpu->uart.data_out = data;
        cpu->uart.txbit = SIO_START;
        break;
    case 0xa0: cpu->p2 = data; port_out(cpu, 2, data); break;
    case 0xa8: cpu->ie = data; cpu->irq_delayed = 0xffff; break;
    case 0xb0: p3_w(cpu, data); break;
    case 0xb8: cpu->ip = data; cpu->irq_delayed = 0xffff; break; /* update_irq_prio(): IRQ_PRIO */
    case 0xd0: cpu->psw = (u8)((cpu->psw & 0x01) | (data & 0xfe)); break;
    case 0xe0: acc_w(cpu, data); break;
    case 0xf0: cpu->b = data; break;
    default: break; /* unmapped */
    }
}

MCS51_INLINE u8 read_direct(mcs51_t *cpu, u8 r)
{
    return r < 0x80 ? cpu->iram[r] : sfr_r(cpu, r);
}

MCS51_INLINE void write_direct(mcs51_t *cpu, u8 r, u8 data)
{
    if (r < 0x80)
        cpu->iram[r] = data;
    else
        sfr_w(cpu, r, data);
}

uint8_t mcs51_peek_sfr(const mcs51_t *cpu, uint8_t a)
{
    switch (a)
    {
    case 0x80: return cpu->p0;
    case 0x90: return cpu->p1;
    case 0xa0: return cpu->p2;
    case 0xb0: return cpu->p3;
    default:
    {
        /* the rest have no read side effects */
        mcs51_t tmp = *cpu;
        return sfr_r(&tmp, a);
    }
    }
}

/* ---------------------------------------------------------------------------
 * Serial port
 * ------------------------------------------------------------------------ */

static void S16_HOT(transmit)(mcs51_t *cpu, int state)
{
    if (cpu->uart.txd != state)
    {
        cpu->uart.txd = (u8)state;

        /* P3.1 = SFR(P3) & TxD */
        if (BIT(cpu->p3, 1))
        {
            if (state)
                port_out(cpu, 3, cpu->p3);
            else
                port_out(cpu, 3, cpu->p3 & ~0x02);
        }
    }
}

static void S16_HOT(transmit_receive)(mcs51_t *cpu, int source)
{
    int mode = (BIT(cpu->scon, SCON_SM0) << 1) | BIT(cpu->scon, SCON_SM1);

    if (source == 1) /* timer1 */
        cpu->uart.smod_div = (cpu->uart.smod_div + 1) & !BIT(cpu->pcon, PCON_SMOD);

    switch (mode)
    {
    /* 8 bit shifter - rate set by clock freq / 12 */
    case 0:
        if (source == 0)
        {
            /* TODO (MAME): mode 0 serial input is unemulated
             * FIXME (MAME): output timing is highly simplified and incorrect */
            switch (cpu->uart.txbit)
            {
            case SIO_IDLE:
                break;
            case SIO_START:
                cpu->p3 |= 0x03;
                port_out(cpu, 3, cpu->p3);
                cpu->uart.txbit = SIO_DATA0;
                break;
            case SIO_DATA0: case SIO_DATA1: case SIO_DATA2: case SIO_DATA3:
            case SIO_DATA4: case SIO_DATA5: case SIO_DATA6: case SIO_DATA7:
                cpu->p3 &= ~0x03;
                if (BIT(cpu->uart.data_out, cpu->uart.txbit - SIO_DATA0))
                    cpu->p3 |= 1U << 0;
                port_out(cpu, 3, cpu->p3);

                if (cpu->uart.txbit == SIO_DATA7)
                {
                    set_ti(1);
                    cpu->uart.txbit = SIO_STOP;
                }
                else
                    cpu->uart.txbit++;
                break;
            case SIO_STOP:
                cpu->p3 |= 0x03;
                port_out(cpu, 3, cpu->p3);
                cpu->uart.txbit = SIO_IDLE;
                break;
            }
        }
        return;
    /* 8 bit uart (+ start,stop bit) - baud set by timer1 */
    case 1:
    case 3:
        if (source == 1) /* handle_8bit_uart_clock() */
        {
            cpu->uart.tx_clk += !cpu->uart.smod_div;
            cpu->uart.rx_clk += !cpu->uart.smod_div;
        }
        break;
    /* 9 bit uart */
    case 2:
        cpu->uart.rx_clk += (source == 0) ? (BIT(cpu->pcon, PCON_SMOD) ? 6 : 3) : 0; /* clock / 12 * 3 / 8 (16) = clock / 32 (64) */
        cpu->uart.tx_clk += (source == 0) ? (BIT(cpu->pcon, PCON_SMOD) ? 6 : 3) : 0; /* clock / 12 */
        break;
    }

    /* transmit */
    if (cpu->uart.tx_clk >= 16)
    {
        cpu->uart.tx_clk &= 0x0f;

        switch (cpu->uart.txbit)
        {
        case SIO_IDLE:
            transmit(cpu, 1);
            break;
        case SIO_START:
            transmit(cpu, 0);
            cpu->uart.txbit = SIO_DATA0;
            break;
        case SIO_DATA0: case SIO_DATA1: case SIO_DATA2: case SIO_DATA3:
        case SIO_DATA4: case SIO_DATA5: case SIO_DATA6: case SIO_DATA7:
            transmit(cpu, BIT(cpu->uart.data_out, cpu->uart.txbit - SIO_DATA0));

            /* mode 1 has no data8/parity bit */
            if (mode == 1 && cpu->uart.txbit == SIO_DATA7)
                cpu->uart.txbit = SIO_STOP;
            else
                cpu->uart.txbit++;
            break;
        case SIO_DATA8: /* data8/parity bit */
            transmit(cpu, BIT(cpu->scon, SCON_TB8));
            cpu->uart.txbit = SIO_STOP;
            break;
        case SIO_STOP:
            transmit(cpu, 1);
            set_ti(1);
            cpu->uart.txbit = SIO_IDLE;
            break;
        }
    }

    /* receive */
    if (cpu->uart.rx_clk >= 16 || cpu->uart.rxbit < SIO_START)
    {
        cpu->uart.rx_clk &= 0x0f;

        if (BIT(cpu->scon, SCON_REN))
        {
            /* directly read RXD input */
            int const data = BIT(port_in(cpu, 3), 0);

            switch (cpu->uart.rxbit)
            {
            case SIO_IDLE:
                if (data)
                    cpu->uart.rxbit = SIO_START_LE;
                break;
            case SIO_START_LE: /* start bit leading edge */
                if (!data)
                {
                    cpu->uart.rxbit = SIO_START;
                    cpu->uart.rx_clk = 8;
                }
                break;
            case SIO_START:
                if (!data)
                {
                    cpu->uart.data_in = 0;
                    cpu->uart.rxbit = SIO_DATA0;
                }
                else
                {
                    /* false start bit */
                    cpu->uart.rxbit = SIO_START_LE;
                }
                break;
            case SIO_DATA0: case SIO_DATA1: case SIO_DATA2: case SIO_DATA3:
            case SIO_DATA4: case SIO_DATA5: case SIO_DATA6: case SIO_DATA7:
                if (data)
                    cpu->uart.data_in = (u8)(cpu->uart.data_in | (1U << (cpu->uart.rxbit - SIO_DATA0)));

                /* mode 1 has no data8/parity bit */
                if (mode == 1 && cpu->uart.rxbit == SIO_DATA7)
                    cpu->uart.rxbit = SIO_STOP;
                else
                    cpu->uart.rxbit++;
                break;
            case SIO_DATA8: /* data8/parity bit */
                cpu->uart.rxb8 = (u8)data;
                cpu->uart.rxbit = SIO_STOP;
                break;
            case SIO_STOP:
                if (!BIT(cpu->scon, SCON_RI))
                {
                    switch (mode)
                    {
                    case 1:
                        cpu->sbuf = cpu->uart.data_in;
                        if (!BIT(cpu->scon, SCON_SM2))
                        {
                            /* RB8 contains stop bit */
                            set_rb8(data);
                            set_ri(1);
                        }
                        else if (data)
                        {
                            /* RI if valid stop bit */
                            set_ri(1);
                        }
                        break;
                    case 2:
                    case 3:
                        cpu->sbuf = cpu->uart.data_in;
                        set_rb8(cpu->uart.rxb8);

                        /* no RI if SM2 && !RB8 */
                        if (!BIT(cpu->scon, SCON_SM2) || BIT(cpu->scon, SCON_RB8))
                            set_ri(1);
                        break;
                    }
                }
                /* else: rx overrun, the data is discarded */

                /* next state depends on stop bit validity */
                if (data)
                    cpu->uart.rxbit = SIO_START_LE;
                else
                    cpu->uart.rxbit = SIO_IDLE;
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Timers
 * ------------------------------------------------------------------------ */

/* MAME's timer_running(), for the T0/T1 inputs (timer1_split_uses_input() is
 * false on the 8051) */
MCS51_INLINE int timer_running(const mcs51_t *cpu, int timer)
{
    int const running = BIT(cpu->tcon, timer ? TCON_TR1 : TCON_TR0);
    return running && (!BIT(cpu->tmod, timer ? TMOD_GATE1 : TMOD_GATE0) ||
                       !BIT(cpu->last_line_state, timer ? MCS51_INT1_LINE : MCS51_INT0_LINE));
}

static void S16_HOT(update_timer_t0)(mcs51_t *cpu, int cycles)
{
    int mode = (BIT(cpu->tmod, TMOD_M0_1) << 1) | BIT(cpu->tmod, TMOD_M0_0);
    u32 count;

    if (BIT(cpu->tcon, TCON_TR0))
    {
        /* counter / external input */
        u32 delta = BIT(cpu->tmod, TMOD_CT0) ? (u32)cpu->t0_cnt : (u32)cycles;

        /* taken, reset */
        cpu->t0_cnt = 0;

        /* INT0 is active low; GATE uses its pin level, independently of IE0. */
        if (BIT(cpu->tmod, TMOD_GATE0) && BIT(cpu->last_line_state, MCS51_INT0_LINE))
            delta = 0;

        switch (mode)
        {
        case 0: /* 13 Bit Timer Mode */
            count = ((u32)cpu->th0 << 5) | (cpu->tl0 & 0x1f);
            count += delta;
            if (count & 0xffffe000) /* Check for overflow */
                set_tf0(1);
            cpu->th0 = (u8)(count >> 5);
            cpu->tl0 = count & 0x1f;
            break;
        case 1: /* 16 Bit Timer Mode */
            count = ((u32)cpu->th0 << 8) | cpu->tl0;
            count += delta;
            if (count & 0xffff0000) /* Check for overflow */
                set_tf0(1);
            cpu->th0 = (u8)(count >> 8);
            cpu->tl0 = (u8)count;
            break;
        case 2: /* 8 Bit Autoreload */
            count = (u32)cpu->tl0 + delta;
            if (count & 0xffffff00) /* Check for overflow */
            {
                set_tf0(1);
                count += cpu->th0; /* Reload timer */
            }
            /* Update new values of the counter */
            cpu->tl0 = (u8)count;
            break;
        case 3: /* Split Timer 1 */
            count = (u32)cpu->tl0 + delta;
            if (count & 0xffffff00) /* Check for overflow */
                set_tf0(1);
            cpu->tl0 = (u8)count; /* Update new values of the counter */
            break;
        }
    }
    if (BIT(cpu->tcon, TCON_TR1))
    {
        if (mode == 3)
        {
            /* Split Timer 2 */
            count = (u32)cpu->th0 + (u32)cycles; /* No gate control or counting ! */
            if (count & 0xffffff00)              /* Check for overflow */
                set_tf1(1);
            cpu->th0 = (u8)count; /* Update new values of the counter */
        }
    }
}

/*
From the DS5002FP User Manual:
When Timer 1 is selected for operation in Mode 3, it stops counting and holds its current value. This
action is the same as setting TR1 = 0. When Timer 0 is selected in Mode 3, Timer 1's control bits are
stolen as described above. As a result, Timer 1's functions are limited in this MODE. It is forced to
operate as a timer whose clock in-put is 12 tCLK and it cannot generate an interrupt on overflow. In
addition, it also cannot be used with the GATE function. However, it can be started and stopped by
switching it into or out of Mode 3 or it can be assigned as a baud rate generator for the serial port.

Intel documentation:
Timer 1 may still be used in modes 0, 1, and 2, while timer 0
is in mode 3. With one important exception:  No interrupts
will be generated by timer 1 while timer 0 is using the TF1
overflow flag
*/
static void S16_HOT(update_timer_t1)(mcs51_t *cpu, int cycles)
{
    u8 mode = (u8)((BIT(cpu->tmod, TMOD_M1_1) << 1) | BIT(cpu->tmod, TMOD_M1_0));
    u8 mode_0 = (u8)((BIT(cpu->tmod, TMOD_M0_1) << 1) | BIT(cpu->tmod, TMOD_M0_0));
    u32 count;

    if (mode_0 != 3)
    {
        if (BIT(cpu->tcon, TCON_TR1))
        {
            u32 overflow = 0;

            /* counter / external input */
            u32 delta = BIT(cpu->tmod, TMOD_CT1) ? (u32)cpu->t1_cnt : (u32)cycles;

            /* taken, reset */
            cpu->t1_cnt = 0;

            /* INT1 is active low; GATE uses its pin level, independently of IE1. */
            if (BIT(cpu->tmod, TMOD_GATE1) && BIT(cpu->last_line_state, MCS51_INT1_LINE))
                delta = 0;

            switch (mode)
            {
            case 0: /* 13 Bit Timer Mode */
                count = ((u32)cpu->th1 << 5) | (cpu->tl1 & 0x1f);
                count += delta;
                overflow = count & 0xffffe000; /* Check for overflow */
                cpu->th1 = (u8)(count >> 5);
                cpu->tl1 = count & 0x1f;
                break;
            case 1: /* 16 Bit Timer Mode */
                count = ((u32)cpu->th1 << 8) | cpu->tl1;
                count += delta;
                overflow = count & 0xffff0000; /* Check for overflow */
                cpu->th1 = (u8)(count >> 8);
                cpu->tl1 = (u8)count;
                break;
            case 2: /* 8 Bit Autoreload */
                count = (u32)cpu->tl1 + delta;
                overflow = count & 0xffffff00; /* Check for overflow */
                if (overflow)
                    count += cpu->th1; /* Reload timer */
                /* Update new values of the counter */
                cpu->tl1 = (u8)count;
                break;
            case 3:
                /* do nothing */
                break;
            }
            if (overflow)
            {
                set_tf1(1);
                transmit_receive(cpu, 1);
            }
        }
    }
    else
    {
        /* timer 0 in mode 3: timer 1 runs on, without TR1, gate or TF1 */
        u32 overflow = 0;
        u32 delta = (u32)cycles;

        /* taken, reset */
        cpu->t1_cnt = 0;

        switch (mode)
        {
        case 0: /* 13 Bit Timer Mode */
            count = ((u32)cpu->th1 << 5) | (cpu->tl1 & 0x1f);
            count += delta;
            overflow = count & 0xffffe000; /* Check for overflow */
            cpu->th1 = (u8)(count >> 5);
            cpu->tl1 = count & 0x1f;
            break;
        case 1: /* 16 Bit Timer Mode */
            count = ((u32)cpu->th1 << 8) | cpu->tl1;
            count += delta;
            overflow = count & 0xffff0000; /* Check for overflow */
            cpu->th1 = (u8)(count >> 8);
            cpu->tl1 = (u8)count;
            break;
        case 2: /* 8 Bit Autoreload */
            count = (u32)cpu->tl1 + delta;
            overflow = count & 0xffffff00; /* Check for overflow */
            if (overflow)
                count += cpu->th1; /* Reload timer */
            /* Update new values of the counter */
            cpu->tl1 = (u8)count;
            break;
        case 3:
            /* do nothing */
            break;
        }
        if (overflow)
            transmit_receive(cpu, 1);
    }
}

/* ---------------------------------------------------------------------------
 * Interrupts
 * ------------------------------------------------------------------------ */

MCS51_INLINE u16 pending_irq_flags(const mcs51_t *cpu, u16 int_mask)
{
    u16 ints = (u16)(BIT(cpu->tcon, TCON_IE0) | (BIT(cpu->tcon, TCON_TF0) << 1) | (BIT(cpu->tcon, TCON_IE1) << 2) |
                     (BIT(cpu->tcon, TCON_TF1) << 3) | ((BIT(cpu->scon, SCON_RI) | BIT(cpu->scon, SCON_TI)) << 4));
    return ints & int_mask;
}

MCS51_INLINE void push_pc(mcs51_t *cpu)
{
    idata_w(cpu, ++cpu->sp, (u8)cpu->pc);        /* Store low byte of PC to Internal Ram */
    idata_w(cpu, ++cpu->sp, (u8)(cpu->pc >> 8)); /* Store hi byte of PC to next address in Internal Ram */
}

MCS51_INLINE void pop_pc(mcs51_t *cpu)
{
    u16 pc = (u16)(idata_r(cpu, cpu->sp--) << 8); /* Store hi byte to PC */
    cpu->pc = pc | idata_r(cpu, cpu->sp--);       /* Store lo byte to PC */
}

MCS51_INLINE void clear_current_irq(mcs51_t *cpu)
{
    if (cpu->cur_irq_prio >= 0)
        cpu->irq_active &= (u8)~(1 << cpu->cur_irq_prio);
    if (cpu->irq_active & 4)
        cpu->cur_irq_prio = 2;
    else if (cpu->irq_active & 2)
        cpu->cur_irq_prio = 1;
    else if (cpu->irq_active & 1)
        cpu->cur_irq_prio = 0;
    else
        cpu->cur_irq_prio = -1;
}

/*
Check for pending Interrupts and process - returns # of cycles used for the int

Note about priority & interrupting interrupts..
1) A high priority interrupt cannot be interrupted by anything!
2) A low priority interrupt can ONLY be interrupted by a high priority interrupt
3) If more than 1 Interrupt Flag is set (ie, 2 simultaneous requests occur),
   the following logic works as follows:
   1) If two requests come in of different priority levels, the higher one is selected..
   2) If the requests are of the same level, an internal order is used:
       a) IEO
       b) TFO
       c) IE1
       d) TF1
       e) RI+TI
*/
MCS51_INLINE int check_irqs(mcs51_t *cpu)
{
    /* Abort if all interrupts disabled or none pending */
    u16 ints = pending_irq_flags(cpu, BIT(cpu->ie, IE_A) ? cpu->ie : 0);

    /* Flags are sampled in one machine cycle and polled in the next, so a flag
     * set in the last cycle of an instruction is only seen after the next one.
     * RETI and IE/IP writes inhibit every source for that polling cycle. */
    ints &= (u16)~cpu->irq_delayed;
    cpu->irq_delayed = 0;

    if (!ints)
        return 0;

    int source = 0;
    int priority_request = -1;
    for (int i = 0; i < 5; i++)
    {
        if (!BIT(ints, i))
            continue;

        int const priority = IRQ_PRIO(cpu, i);
        if (priority > priority_request)
        {
            priority_request = priority;
            source = i;
        }
    }
    if (priority_request < 0)
        return 0;

    /* Skip the interrupt request if currently processing interrupt
     * and the new request does not have a higher priority */
    if (cpu->irq_active && (priority_request <= cpu->cur_irq_prio))
        return 0;

    u8 const int_vec = (u8)((source << 3) | 3);

    /* indicate we took the external IRQ */
    if (int_vec == V_IE0)
    {
        /* Hack to work around polling latency issue with JB INT0 */
        if (cpu->last_op == 0x20 && cpu->last_bit == 0xb2)
            cpu->pc = (u16)(cpu->ppc + 3);
    }
    else if (int_vec == V_IE1)
    {
        /* Hack to work around polling latency issue with JB INT1 */
        if (cpu->last_op == 0x20 && cpu->last_bit == 0xb3)
            cpu->pc = (u16)(cpu->ppc + 3);
    }

    /* (the next opcode is fetched in the polling cycle and then discarded) */

    /* Save current pc to stack, set pc to new interrupt vector */
    push_pc(cpu);
    cpu->pc = int_vec;
    cpu->effects++; /* pico-system16: for the loop skip */

    /* Set current Irq & Priority being serviced */
    cpu->cur_irq_prio = (s8)priority_request;
    cpu->irq_active |= (u8)(1 << priority_request);

    /* Clear any interrupt flags that should be cleared since we're servicing the irq! */
    switch (int_vec)
    {
    case V_IE0:
        /* External Int Flag only cleared when configured as Edge Triggered.. */
        if (BIT(cpu->tcon, TCON_IT0))
            set_ie0(0);
        break;
    case V_TF0:
        /* Timer 0 - Always clear Flag */
        set_tf0(0);
        break;
    case V_IE1:
        /* External Int Flag only cleared when configured as Edge Triggered.. */
        if (BIT(cpu->tcon, TCON_IT1))
            set_ie1(0);
        break;
    case V_TF1:
        /* Timer 1 - Always clear Flag */
        set_tf1(0);
        break;
    case V_RITI:
        /* no flags are cleared, TI and RI remain set until reset by software */
        break;
    }
    return 2; /* interrupt_taken() */
}

void S16_HOT(mcs51_set_irq_line)(mcs51_t *cpu, int irqline, int state)
{
    /* From the manual:
     *
     * <cite>In operation all the interrupt flags are latched into the
     * interrupt control system during State 5 of every machine cycle.
     * The samples are polled during the following machine cycle.</cite>
     *
     * ==> Since we do not emulate sub-states, this assumes that the signal is present
     * for at least one cycle (12 states)
     */
    if (irqline < 0 || irqline > MCS51_T1_LINE)
        return;
    u32 new_state = (cpu->last_line_state & ~(1u << irqline)) | ((u32)(state != 0) << irqline);

    /* detect 0->1 transitions */
    u32 tr_state = (~cpu->last_line_state) & new_state;

    switch (irqline)
    {
    /* External Interrupt 0 */
    case MCS51_INT0_LINE:
        /* Line Asserted? */
        if (state)
        {
            /* Need cleared->active line transition? (Logical 1-0 Pulse on the line) - CLEAR->ASSERT Transition since INT0 active lo! */
            if (BIT(cpu->tcon, TCON_IT0))
            {
                if (BIT(tr_state, MCS51_INT0_LINE))
                    set_ie0(1);
            }
            else
                set_ie0(1); /* Nope, just set it.. */
        }
        else
        {
            if (!BIT(cpu->tcon, TCON_IT0)) /* clear if level triggered */
                set_ie0(0);
        }
        break;

    /* External Interrupt 1 */
    case MCS51_INT1_LINE:
        if (state)
        {
            if (BIT(cpu->tcon, TCON_IT1))
            {
                if (BIT(tr_state, MCS51_INT1_LINE))
                    set_ie1(1);
            }
            else
                set_ie1(1);
        }
        else
        {
            if (!BIT(cpu->tcon, TCON_IT1)) /* clear if level triggered */
                set_ie1(0);
        }
        break;

    case MCS51_T0_LINE:
        if (BIT(tr_state, MCS51_T0_LINE) && timer_running(cpu, 0))
            cpu->t0_cnt++;
        break;

    case MCS51_T1_LINE:
        if (BIT(tr_state, MCS51_T1_LINE) && timer_running(cpu, 1))
            cpu->t1_cnt++;
        break;
    }
    cpu->last_line_state = new_state;
}

/* ---------------------------------------------------------------------------
 * Machine cycles
 * ------------------------------------------------------------------------ */

/* MAME's update_peripherals(): one machine cycle */
MCS51_INLINE void update_peripherals(mcs51_t *cpu)
{
    update_timer_t0(cpu, 1);
    update_timer_t1(cpu, 1);
    transmit_receive(cpu, 0);
}

/* MAME's burn_cycles() */
static void S16_HOT(burn_cycles_ref)(mcs51_t *cpu, int cycles)
{
    while (cycles--)
    {
        u16 const before = cycles ? 0 : pending_irq_flags(cpu, 0xffff);

        cpu->icount--;

        update_peripherals(cpu);

        /* remember flags raised in the instruction's last cycle */
        if (!cycles)
            cpu->irq_delayed |= pending_irq_flags(cpu, 0xffff) & ~before;
    }
}

#ifndef MCS51_NO_FAST_BURN
/* Adds delta to a timer in mode 0 (13 bits), 1 (16 bits) or 2/3 (TL only),
 * as update_timer_t0/t1 do; 0, having changed nothing, if it overflows. */
MCS51_INLINE int timer_add(u32 *th, u32 *tl, int mode, u32 delta)
{
    u32 count;
    switch (mode)
    {
    case 0:
        count = ((*th << 5) | (*tl & 0x1f)) + delta;
        if (count > 0x1fff)
            return 0;
        *th = count >> 5;
        *tl = count & 0x1f;
        return 1;
    case 1:
        count = ((*th << 8) | *tl) + delta;
        if (count > 0xffff)
            return 0;
        *th = count >> 8;
        *tl = count & 0xff;
        return 1;
    default:
        count = *tl + delta;
        if (count > 0xff)
            return 0;
        *tl = count;
        return 1;
    }
}

/* Takes `n` machine cycles at once when that gives what n calls of
 * update_peripherals() would: no timer overflows in them (so no TF0/TF1, no
 * baud clock, no auto-reload), and transmit_receive(0) does nothing (serial
 * mode 0 with nothing to send, or mode 1/3 with the receiver off or past its
 * start bit: its clocks then only move on timer 1 overflows). No interrupt
 * flag changes then, so irq_delayed stays as it is. Per cycle, a counter
 * (C/T) takes all its pending edges in the first cycle and nothing after, a
 * timer one count per cycle: n counts at once is the same, and in mode 0 TL
 * loses its top 3 bits either way. Returns 0, having changed nothing, when
 * it cannot. */
MCS51_INLINE int burn_fast(mcs51_t *cpu, int n)
{
    const u8 scon = cpu->scon;
    const int sm = scon >> 6;
    if (sm == 0)
    {
        if (cpu->uart.txbit != SIO_IDLE)
            return 0;
    }
    else if (sm == 2 || (BIT(scon, SCON_REN) && cpu->uart.rxbit < SIO_START))
        return 0;

    const u8 tcon = cpu->tcon, tmod = cpu->tmod;
    const int mode_0 = tmod & 3, mode_1 = (tmod >> 4) & 3;
    u32 th0 = cpu->th0, tl0 = cpu->tl0, th1 = cpu->th1, tl1 = cpu->tl1;
    int take_t0 = 0, take_t1 = 0;

    if (BIT(tcon, TCON_TR0))
    {
        u32 delta = BIT(tmod, TMOD_CT0) ? (u32)cpu->t0_cnt : (u32)n;
        if (BIT(tmod, TMOD_GATE0) && BIT(cpu->last_line_state, MCS51_INT0_LINE))
            delta = 0;
        if (!timer_add(&th0, &tl0, mode_0, delta))
            return 0;
        take_t0 = 1;
    }
    if (BIT(tcon, TCON_TR1) && mode_0 == 3)
    {
        /* split timer 0: TH0 counts on TR1 */
        u32 count = th0 + (u32)n;
        if (count > 0xff)
            return 0;
        th0 = count;
    }
    if (mode_0 != 3)
    {
        if (BIT(tcon, TCON_TR1))
        {
            u32 delta = BIT(tmod, TMOD_CT1) ? (u32)cpu->t1_cnt : (u32)n;
            if (BIT(tmod, TMOD_GATE1) && BIT(cpu->last_line_state, MCS51_INT1_LINE))
                delta = 0;
            if (mode_1 != 3 && !timer_add(&th1, &tl1, mode_1, delta))
                return 0;
            take_t1 = 1;
        }
    }
    else
    {
        /* timer 0 in mode 3: timer 1 runs on regardless */
        if (mode_1 != 3 && !timer_add(&th1, &tl1, mode_1, (u32)n))
            return 0;
        take_t1 = 1;
    }

    cpu->th0 = (u8)th0;
    cpu->tl0 = (u8)tl0;
    cpu->th1 = (u8)th1;
    cpu->tl1 = (u8)tl1;
    if (take_t0)
        cpu->t0_cnt = 0;
    if (take_t1)
        cpu->t1_cnt = 0;
    cpu->icount -= n;
    return 1;
}
#endif

static void S16_HOT(burn_cycles)(mcs51_t *cpu, int cycles)
{
#ifndef MCS51_NO_FAST_BURN
    if (burn_fast(cpu, cycles))
        return;
#endif
    burn_cycles_ref(cpu, cycles);
}

/* ---------------------------------------------------------------------------
 * Instruction helpers (mcs51ops.cpp)
 * ------------------------------------------------------------------------ */

static u8 S16_HOT(bit_address_r)(mcs51_t *cpu, u8 offset)
{
    cpu->last_bit = offset;

    /* User defined bit addresses 0x20-0x2f (values are 0x0-0x7f) */
    if (offset < 0x80)
        return (cpu->iram[((offset & 0x78) >> 3) + 0x20] >> (offset & 7)) & 1;
    /* SFR bit addressable registers */
    return (sfr_r(cpu, (u8)(((offset & 0x78) >> 3) * 8 + 0x80)) >> (offset & 7)) & 1;
}

static void S16_HOT(bit_address_w)(mcs51_t *cpu, u8 offset, u8 bit)
{
    int const bit_pos = offset & 7;
    u8 const b = (u8)((bit & 1) << bit_pos);
    u8 const mask = (u8)~(1 << bit_pos);

    /* User defined bit addresses 0x20-0x2f (values are 0x0-0x7f) */
    if (offset < 0x80)
    {
        u8 *p = &cpu->iram[((offset & 0x78) >> 3) + 0x20];
        *p = (u8)((*p & mask) | b);
    }
    /* SFR bit addressable registers */
    else
    {
        u8 const word = (u8)(((offset & 0x78) >> 3) * 8 + 0x80);
        sfr_w(cpu, word, (u8)((sfr_r(cpu, word) & mask) | b));
    }
}

MCS51_INLINE u8 r_reg(const mcs51_t *cpu, u8 r)
{
    return cpu->iram[r | (cpu->psw & 0x18)];
}

MCS51_INLINE void set_reg(mcs51_t *cpu, u8 r, u8 v)
{
    cpu->iram[r | (cpu->psw & 0x18)] = v;
}

MCS51_INLINE void do_add_flags(mcs51_t *cpu, u8 a, u8 data, u8 c)
{
    u16 result = (u16)(a + data + c);
    s16 result1 = (s16)((s8)a + (s8)data + c);

    cpu->psw = (u8)((cpu->psw & 0x7f) | ((result & 0x100) >> 1));
    result = (u16)((a & 0x0f) + (data & 0x0f) + c);
    set_ac((result & 0x10) >> 4);
    set_ov(result1 < -128 || result1 > 127);
}

MCS51_INLINE void do_sub_flags(mcs51_t *cpu, u8 a, u8 data, u8 c)
{
    u16 result = (u16)(a - (data + c));
    s16 result1 = (s16)((s8)a - (s8)(data + c));

    cpu->psw = (u8)((cpu->psw & 0x7f) | ((result & 0x100) >> 1));
    result = (u16)((a & 0x0f) - ((data & 0x0f) + c));
    set_ac((result & 0x10) >> 4);
    set_ov((result1 < -128 || result1 > 127));
}

#define CY BIT(cpu->psw, PSW_CY)
#define REL_JUMP(rel) (cpu->pc = (u16)(cpu->pc + (rel)))

MCS51_INLINE void add_a(mcs51_t *cpu, u8 data)
{
    u8 result = (u8)(cpu->acc + data);
    do_add_flags(cpu, cpu->acc, data, 0);
    acc_w(cpu, result);
}

MCS51_INLINE void addc_a(mcs51_t *cpu, u8 data)
{
    u8 const c = CY;
    u8 result = (u8)(cpu->acc + data + c);
    do_add_flags(cpu, cpu->acc, data, c);
    acc_w(cpu, result);
}

MCS51_INLINE void subb_a(mcs51_t *cpu, u8 data)
{
    u8 const c = CY;
    u8 result = (u8)(cpu->acc - data - c);
    do_sub_flags(cpu, cpu->acc, data, c);
    acc_w(cpu, result);
}

/* CJNE: jump if not equal, CY = first < second */
MCS51_INLINE void cjne(mcs51_t *cpu, u8 a, u8 data, s8 rel_addr)
{
    if (a != data)
        REL_JUMP(rel_addr);
    set_cy(a < data);
}

/* DA A */
MCS51_INLINE void da_a(mcs51_t *cpu)
{
    /* The carry flag will be set if the result is > 0x99, but not cleared otherwise */
    u16 new_acc = cpu->acc;
    if (BIT(cpu->psw, PSW_AC) || (new_acc & 0x0f) > 0x09)
        new_acc += 0x06;
    if (CY || ((new_acc & 0xf0) > 0x90) || (new_acc & ~0xff))
        new_acc += 0x60;
    acc_w(cpu, (u8)new_acc);
    if (new_acc & ~0xff)
        cpu->psw |= 0x80;
}

/* DIV AB */
MCS51_INLINE void div_ab(mcs51_t *cpu)
{
    if (cpu->b == 0)
    {
        /* Overflow flag is set! (A and B are undefined according to the manual; left as is) */
        set_ov(1);
    }
    else
    {
        u8 a = (u8)(cpu->acc / cpu->b);
        u8 b = (u8)(cpu->acc % cpu->b);
        /* A gets quotient byte, B gets remainder byte */
        acc_w(cpu, a);
        cpu->b = b;
        /* Overflow flag is cleared */
        set_ov(0);
    }
    /* Carry Flag is always cleared */
    cpu->psw &= 0x7f;
}

/* MUL AB */
MCS51_INLINE void mul_ab(mcs51_t *cpu)
{
    u16 result = (u16)(cpu->acc * cpu->b);
    /* A gets lo bits, B gets hi bits of result */
    cpu->b = (u8)((result & 0xff00) >> 8);
    acc_w(cpu, (u8)(result & 0x00ff));
    /* Set flags: OV from bit 8 of the product only, as MAME (the datasheet: product > 0xFF) */
    set_ov((result & 0x100) >> 8);
    cpu->psw &= 0x7f; /* Carry Flag always cleared */
}

/* ---------------------------------------------------------------------------
 * execute_op()
 * ------------------------------------------------------------------------ */

static void S16_HOT(execute_op)(mcs51_t *cpu, u8 op)
{
    u8 addr, data, t;
    s8 rel;

    cpu->last_op = op;

    switch (op)
    {
    case 0x00: /* NOP */
        break;

    case 0x01: case 0x21: case 0x41: case 0x61: case 0x81: case 0xa1: case 0xc1: case 0xe1: /* AJMP code addr */
        addr = ROP();
        cpu->pc = (u16)((cpu->pc & 0xf800) | ((op & 0xe0) << 3) | addr);
        break;

    case 0x11: case 0x31: case 0x51: case 0x71: case 0x91: case 0xb1: case 0xd1: case 0xf1: /* ACALL code addr */
        addr = ROP();
        push_pc(cpu);
        cpu->pc = (u16)((cpu->pc & 0xf800) | ((op & 0xe0) << 3) | addr);
        break;

    case 0x02: /* LJMP code addr */
    {
        u8 hi = ROP();
        u8 lo = ROP();
        cpu->pc = (u16)((hi << 8) | lo);
        break;
    }

    case 0x12: /* LCALL code addr */
    {
        u8 hi = ROP();
        u8 lo = ROP();
        push_pc(cpu);
        cpu->pc = (u16)((hi << 8) | lo);
        break;
    }

    case 0x03: /* RR A */
        acc_w(cpu, (u8)(((cpu->acc >> 1) & 0x7f) | ((cpu->acc & 1) << 7)));
        break;

    case 0x13: /* RRC A */
    {
        u8 carry = cpu->acc & 1;
        acc_w(cpu, (u8)(((cpu->acc >> 1) & 0x7f) | (CY << 7)));
        set_cy(carry);
        break;
    }

    case 0x23: /* RL A */
        acc_w(cpu, (u8)(((cpu->acc << 1) & 0xfe) | ((cpu->acc & 0x80) >> 7)));
        break;

    case 0x33: /* RLC A */
    {
        u8 carry = (u8)((cpu->acc & 0x80) >> 7);
        acc_w(cpu, (u8)(((cpu->acc << 1) & 0xfe) | CY));
        set_cy(carry);
        break;
    }

    case 0x04: /* INC A */
        acc_w(cpu, (u8)(cpu->acc + 1));
        break;

    case 0x05: /* INC data addr */
        cpu->rwm = 1;
        addr = ROP();
        data = read_direct(cpu, addr);
        write_direct(cpu, addr, (u8)(data + 1));
        cpu->rwm = 0;
        break;

    case 0x06: case 0x07: /* INC @R0/@R1 */
        t = r_reg(cpu, op & 1);
        idata_w(cpu, t, (u8)(idata_r(cpu, t) + 1));
        break;

    case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e: case 0x0f: /* INC R0 to R7 */
        set_reg(cpu, op & 7, (u8)(r_reg(cpu, op & 7) + 1));
        break;

    case 0x10: /* JBC bit addr, code addr */
        cpu->rwm = 1;
        addr = ROP();
        rel = (s8)ROP();
        if (bit_address_r(cpu, addr))
        {
            REL_JUMP(rel);
            bit_address_w(cpu, addr, 0); /* Clear Bit also */
        }
        cpu->rwm = 0;
        break;

    case 0x14: /* DEC A */
        acc_w(cpu, (u8)(cpu->acc - 1));
        break;

    case 0x15: /* DEC data addr */
        cpu->rwm = 1;
        addr = ROP();
        data = read_direct(cpu, addr);
        write_direct(cpu, addr, (u8)(data - 1));
        cpu->rwm = 0;
        break;

    case 0x16: case 0x17: /* DEC @R0/@R1 */
        t = r_reg(cpu, op & 1);
        idata_w(cpu, t, (u8)(idata_r(cpu, t) - 1));
        break;

    case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: /* DEC R0 to R7 */
        set_reg(cpu, op & 7, (u8)(r_reg(cpu, op & 7) - 1));
        break;

    case 0x20: /* JB bit addr, code addr */
        addr = ROP();
        rel = (s8)ROP();
        if (bit_address_r(cpu, addr))
            REL_JUMP(rel);
        break;

    case 0x30: /* JNB bit addr, code addr */
        addr = ROP();
        rel = (s8)ROP();
        if (!bit_address_r(cpu, addr))
            REL_JUMP(rel);
        break;

    case 0x40: /* JC code addr */
        rel = (s8)ROP();
        if (CY)
            REL_JUMP(rel);
        break;

    case 0x50: /* JNC code addr */
        rel = (s8)ROP();
        if (!CY)
            REL_JUMP(rel);
        break;

    case 0x60: /* JZ code addr */
        rel = (s8)ROP();
        if (cpu->acc == 0)
            REL_JUMP(rel);
        break;

    case 0x70: /* JNZ code addr */
        rel = (s8)ROP();
        if (cpu->acc != 0)
            REL_JUMP(rel);
        break;

    case 0x80: /* SJMP code addr */
        rel = (s8)ROP();
        REL_JUMP(rel);
        break;

    case 0x22: /* RET */
        pop_pc(cpu);
        break;

    case 0x32: /* RETI */
        pop_pc(cpu);
        clear_current_irq(cpu);
        cpu->irq_delayed = 0xffff;
        break;

    case 0x24: /* ADD A, #data */
        add_a(cpu, ROP());
        break;
    case 0x25: /* ADD A, data addr */
        addr = ROP();
        add_a(cpu, read_direct(cpu, addr));
        break;
    case 0x26: case 0x27: /* ADD A, @R0/@R1 */
        add_a(cpu, idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x28: case 0x29: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: /* ADD A, R0 to R7 */
        add_a(cpu, r_reg(cpu, op & 7));
        break;

    case 0x34: /* ADDC A, #data */
        addc_a(cpu, ROP());
        break;
    case 0x35: /* ADDC A, data addr */
        addr = ROP();
        addc_a(cpu, read_direct(cpu, addr));
        break;
    case 0x36: case 0x37: /* ADDC A, @R0/@R1 */
        addc_a(cpu, idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: /* ADDC A, R0 to R7 */
        addc_a(cpu, r_reg(cpu, op & 7));
        break;

    case 0x42: /* ORL data addr, A */
        cpu->rwm = 1;
        addr = ROP();
        data = read_direct(cpu, addr);
        write_direct(cpu, addr, data | cpu->acc);
        cpu->rwm = 0;
        break;
    case 0x43: /* ORL data addr, #data */
        cpu->rwm = 1;
        addr = ROP();
        data = ROP();
        write_direct(cpu, addr, read_direct(cpu, addr) | data);
        cpu->rwm = 0;
        break;
    case 0x44: /* ORL A, #data */
        acc_w(cpu, cpu->acc | ROP());
        break;
    case 0x45: /* ORL A, data addr */
        addr = ROP();
        acc_w(cpu, cpu->acc | read_direct(cpu, addr));
        break;
    case 0x46: case 0x47: /* ORL A, @RO/@R1 */
        acc_w(cpu, cpu->acc | idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f: /* ORL A, RO to R7 */
        acc_w(cpu, cpu->acc | r_reg(cpu, op & 7));
        break;

    case 0x52: /* ANL data addr, A */
        cpu->rwm = 1;
        addr = ROP();
        data = read_direct(cpu, addr);
        write_direct(cpu, addr, data & cpu->acc);
        cpu->rwm = 0;
        break;
    case 0x53: /* ANL data addr, #data */
        cpu->rwm = 1;
        addr = ROP();
        data = ROP();
        write_direct(cpu, addr, read_direct(cpu, addr) & data);
        cpu->rwm = 0;
        break;
    case 0x54: /* ANL A, #data */
        acc_w(cpu, cpu->acc & ROP());
        break;
    case 0x55: /* ANL A, data addr */
        addr = ROP();
        acc_w(cpu, cpu->acc & read_direct(cpu, addr));
        break;
    case 0x56: case 0x57: /* ANL A, @RO/@R1 */
        acc_w(cpu, cpu->acc & idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f: /* ANL A, RO to R7 */
        acc_w(cpu, cpu->acc & r_reg(cpu, op & 7));
        break;

    case 0x62: /* XRL data addr, A */
        cpu->rwm = 1;
        addr = ROP();
        data = read_direct(cpu, addr);
        write_direct(cpu, addr, data ^ cpu->acc);
        cpu->rwm = 0;
        break;
    case 0x63: /* XRL data addr, #data */
        cpu->rwm = 1;
        addr = ROP();
        data = ROP();
        write_direct(cpu, addr, read_direct(cpu, addr) ^ data);
        cpu->rwm = 0;
        break;
    case 0x64: /* XRL A, #data */
        acc_w(cpu, cpu->acc ^ ROP());
        break;
    case 0x65: /* XRL A, data addr */
        addr = ROP();
        acc_w(cpu, cpu->acc ^ read_direct(cpu, addr));
        break;
    case 0x66: case 0x67: /* XRL A, @R0/@R1 */
        acc_w(cpu, cpu->acc ^ idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e: case 0x6f: /* XRL A, R0 to R7 */
        acc_w(cpu, cpu->acc ^ r_reg(cpu, op & 7));
        break;

    case 0x72: /* ORL C, bit addr */
        addr = ROP();
        cpu->psw |= (u8)(bit_address_r(cpu, addr) << 7);
        break;
    case 0xa0: /* ORL C, /bit addr */
        addr = ROP();
        cpu->psw |= (u8)((~bit_address_r(cpu, addr) & 1) << 7);
        break;
    case 0x82: /* ANL C, bit addr */
        addr = ROP();
        cpu->psw &= (u8)((bit_address_r(cpu, addr) << 7) | 0x7f);
        break;
    case 0xb0: /* ANL C,/bit addr */
        addr = ROP();
        cpu->psw &= (u8)(((~bit_address_r(cpu, addr) & 1) << 7) | 0x7f);
        break;

    case 0x73: /* JMP @A+DPTR */
        cpu->pc = (u16)(cpu->acc + cpu->dptr);
        break;

    case 0x74: /* MOV A, #data */
        acc_w(cpu, ROP());
        break;
    case 0x75: /* MOV data addr, #data */
        addr = ROP();
        data = ROP();
        write_direct(cpu, addr, data);
        break;
    case 0x76: case 0x77: /* MOV @R0/@R1, #data */
        data = ROP();
        idata_w(cpu, r_reg(cpu, op & 1), data);
        break;
    case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: /* MOV R0 to R7, #data */
        set_reg(cpu, op & 7, ROP());
        break;

    case 0x83: /* MOVC A, @A + PC */
        acc_w(cpu, prog_r(cpu, (u32)cpu->acc + cpu->pc));
        break;

    case 0x84: /* DIV AB */
        div_ab(cpu);
        break;

    case 0x85: /* MOV data addr, data addr (src first, then dst) */
    {
        u8 src = ROP();
        u8 dst = ROP();
        write_direct(cpu, dst, read_direct(cpu, src));
        break;
    }
    case 0x86: case 0x87: /* MOV data addr, @R0/@R1 */
        addr = ROP();
        write_direct(cpu, addr, idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8c: case 0x8d: case 0x8e: case 0x8f: /* MOV data addr,R0 to R7 */
        addr = ROP();
        write_direct(cpu, addr, r_reg(cpu, op & 7));
        break;

    case 0x90: /* MOV DPTR, #data16 */
    {
        u8 hi = ROP();
        u8 lo = ROP();
        cpu->dptr = (u16)((hi << 8) | lo);
        break;
    }
    case 0x92: /* MOV bit addr, C */
        cpu->rwm = 1;
        addr = ROP();
        bit_address_w(cpu, addr, CY);
        cpu->rwm = 0;
        break;
    case 0x93: /* MOVC A, @A + DPTR */
        acc_w(cpu, prog_r(cpu, (u32)cpu->acc + cpu->dptr));
        break;

    case 0x94: /* SUBB A, #data */
        subb_a(cpu, ROP());
        break;
    case 0x95: /* SUBB A, data addr */
        addr = ROP();
        subb_a(cpu, read_direct(cpu, addr));
        break;
    case 0x96: case 0x97: /* SUBB A, @R0/@R1 */
        subb_a(cpu, idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0x98: case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d: case 0x9e: case 0x9f: /* SUBB A, R0 to R7 */
        subb_a(cpu, r_reg(cpu, op & 7));
        break;

    case 0xa2: /* MOV C, bit addr */
        addr = ROP();
        set_cy(bit_address_r(cpu, addr));
        break;
    case 0xa3: /* INC DPTR */
        cpu->dptr++;
        break;
    case 0xa4: /* MUL AB */
        mul_ab(cpu);
        break;
    case 0xa5: /* reserved */
        break;
    case 0xa6: case 0xa7: /* MOV @R0/@R1, data addr */
        addr = ROP();
        idata_w(cpu, r_reg(cpu, op & 1), read_direct(cpu, addr));
        break;
    case 0xa8: case 0xa9: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf: /* MOV R0 to R7, data addr */
        addr = ROP();
        set_reg(cpu, op & 7, read_direct(cpu, addr));
        break;

    case 0xb2: /* CPL bit addr */
        cpu->rwm = 1;
        addr = ROP();
        bit_address_w(cpu, addr, (u8)((~bit_address_r(cpu, addr)) & 1));
        cpu->rwm = 0;
        break;
    case 0xb3: /* CPL C */
        cpu->psw ^= 0x80;
        break;

    case 0xb4: /* CJNE A, #data, code addr */
        data = ROP();
        rel = (s8)ROP();
        cjne(cpu, cpu->acc, data, rel);
        break;
    case 0xb5: /* CJNE A, data addr, code addr */
        addr = ROP();
        rel = (s8)ROP();
        data = read_direct(cpu, addr);
        cjne(cpu, cpu->acc, data, rel);
        break;
    case 0xb6: case 0xb7: /* CJNE @R0/@R1, #data, code addr */
        data = ROP();
        rel = (s8)ROP();
        cjne(cpu, idata_r(cpu, r_reg(cpu, op & 1)), data, rel);
        break;
    case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf: /* CJNE R0 to R7, #data, code addr */
        data = ROP();
        rel = (s8)ROP();
        cjne(cpu, r_reg(cpu, op & 7), data, rel);
        break;

    case 0xc0: /* PUSH data addr */
        addr = ROP();
        cpu->sp++;
        idata_w(cpu, cpu->sp, read_direct(cpu, addr));
        break;
    case 0xd0: /* POP data addr */
        addr = ROP();
        write_direct(cpu, addr, idata_r(cpu, cpu->sp));
        cpu->sp--;
        break;

    case 0xc2: /* CLR bit addr */
        cpu->rwm = 1;
        addr = ROP();
        bit_address_w(cpu, addr, 0);
        cpu->rwm = 0;
        break;
    case 0xc3: /* CLR C */
        cpu->psw &= 0x7f;
        break;
    case 0xc4: /* SWAP A */
        acc_w(cpu, (u8)(((cpu->acc & 0x0f) << 4) | ((cpu->acc & 0xf0) >> 4)));
        break;
    case 0xc5: /* XCH A, data addr */
    {
        addr = ROP();
        data = read_direct(cpu, addr);
        u8 oldacc = cpu->acc;
        acc_w(cpu, data);
        write_direct(cpu, addr, oldacc);
        break;
    }
    case 0xc6: case 0xc7: /* XCH A, @RO/@R1 */
    {
        data = idata_r(cpu, r_reg(cpu, op & 1));
        u8 oldacc = cpu->acc;
        acc_w(cpu, data);
        idata_w(cpu, r_reg(cpu, op & 1), oldacc);
        break;
    }
    case 0xc8: case 0xc9: case 0xca: case 0xcb: case 0xcc: case 0xcd: case 0xce: case 0xcf: /* XCH A, RO to R7 */
    {
        data = r_reg(cpu, op & 7);
        u8 oldacc = cpu->acc;
        acc_w(cpu, data);
        set_reg(cpu, op & 7, oldacc);
        break;
    }

    case 0xd2: /* SETB bit addr */
        cpu->rwm = 1;
        addr = ROP();
        bit_address_w(cpu, addr, 1);
        cpu->rwm = 0;
        break;
    case 0xd3: /* SETB C */
        cpu->psw |= 0x80;
        break;
    case 0xd4: /* DA A */
        da_a(cpu);
        break;
    case 0xd5: /* DJNZ data addr, code addr */
        cpu->rwm = 1;
        addr = ROP();
        rel = (s8)ROP();
        data = (u8)(read_direct(cpu, addr) - 1);
        write_direct(cpu, addr, data);
        if (data != 0)
            REL_JUMP(rel);
        cpu->rwm = 0;
        break;
    case 0xd6: case 0xd7: /* XCHD A, @R0/@R1 */
    {
        u8 acc = cpu->acc;
        u8 ir_data = idata_r(cpu, r_reg(cpu, op & 1));
        acc_w(cpu, (u8)((acc & 0xf0) | (ir_data & 0x0f)));
        idata_w(cpu, r_reg(cpu, op & 1), (u8)((ir_data & 0xf0) | (acc & 0x0f)));
        break;
    }
    case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf: /* DJNZ R0 to R7,code addr */
        rel = (s8)ROP();
        set_reg(cpu, op & 7, (u8)(r_reg(cpu, op & 7) - 1));
        if (r_reg(cpu, op & 7) != 0)
            REL_JUMP(rel);
        break;

    case 0xe0: /* MOVX A,@DPTR */
        acc_w(cpu, xdata_r(cpu, cpu->dptr));
        break;
    case 0xe2: case 0xe3: /* MOVX A, @R0/@R1: P2 drives the high address byte */
        acc_w(cpu, xdata_r(cpu, (u16)(r_reg(cpu, op & 1) | (cpu->p2 << 8))));
        break;
    case 0xe4: /* CLR A */
        acc_w(cpu, 0);
        break;
    case 0xe5: /* MOV A, data addr */
        addr = ROP();
        acc_w(cpu, read_direct(cpu, addr));
        break;
    case 0xe6: case 0xe7: /* MOV A,@RO/@R1 */
        acc_w(cpu, idata_r(cpu, r_reg(cpu, op & 1)));
        break;
    case 0xe8: case 0xe9: case 0xea: case 0xeb: case 0xec: case 0xed: case 0xee: case 0xef: /* MOV A,R0 to R7 */
        acc_w(cpu, r_reg(cpu, op & 7));
        break;

    case 0xf0: /* MOVX @DPTR,A */
        xdata_w(cpu, cpu->dptr, cpu->acc);
        break;
    case 0xf2: case 0xf3: /* MOVX @R0/@R1,A */
        xdata_w(cpu, (u16)(r_reg(cpu, op & 1) | (cpu->p2 << 8)), cpu->acc);
        break;
    case 0xf4: /* CPL A */
        acc_w(cpu, (u8)~cpu->acc);
        break;
    case 0xf5: /* MOV data addr, A */
        addr = ROP();
        write_direct(cpu, addr, cpu->acc);
        break;
    case 0xf6: case 0xf7: /* MOV @R0/@R1, A */
        idata_w(cpu, r_reg(cpu, op & 1), cpu->acc);
        break;
    case 0xf8: case 0xf9: case 0xfa: case 0xfb: case 0xfc: case 0xfd: case 0xfe: case 0xff: /* MOV R0 to R7, A */
        set_reg(cpu, op & 7, cpu->acc);
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Execution, initialisation
 * ------------------------------------------------------------------------ */

int S16_HOT(mcs51_step)(mcs51_t *cpu)
{
    /* check interrupts */
    int inst_cycles = check_irqs(cpu);

    /* process next opcode */
    cpu->ppc = cpu->pc;
    u8 op = ROP();
    inst_cycles += mcs51_cycles[op];
    execute_op(cpu, op);

    /* burn the cycles */
    burn_cycles(cpu, inst_cycles);
    return inst_cycles;
}

#ifndef MCS51_NO_FAST_BURN
/* pico-system16: a wait loop that jumps to itself (SJMP $, or JB/JNB on a bit
 * of the internal RAM, which only the CPU's own interrupt handlers change)
 * repeats unchanged until an interrupt is taken, and nothing can raise one in
 * this run when no enabled interrupt is pending and the cycles to the end of
 * the run burn without a timer overflow or serial activity (burn_fast).
 * Then the repetitions to the end of the run are taken at once, ending where
 * stepping them would (the same cycles, overshoot included, and the same
 * state: each poll would have found nothing and cleared irq_delayed).
 * Called with the loop's instruction just run (pc == ppc). */
static void S16_HOT(idle_skip)(mcs51_t *cpu)
{
    const u8 op = prog_r(cpu, cpu->pc);
    if (op == 0x20 || op == 0x30)
    {
        if (prog_r(cpu, cpu->pc + 1) >= 0x80) /* an SFR's bit: a port, say */
            return;
    }
    else if (op != 0x80)
        return;
    if (pending_irq_flags(cpu, BIT(cpu->ie, IE_A) ? cpu->ie : 0))
        return;
    const int c = mcs51_cycles[op];
    const int k = (cpu->icount + c - 1) / c;
    if (burn_fast(cpu, k * c))
        cpu->irq_delayed = 0;
}

/* pico-system16: the loop skip, for a loop longer than one instruction (the
 * Altered Beast 8751 polls the 68000's memory through the mapper without
 * end). The CPU's evolution is set by its state, the board's (ext_state) and
 * what it reads from outside. So when, between two arrivals at the same
 * address, the CPU state and the board's came back the same, no effect
 * happened (effects: no write outside that state, no interrupt, no change
 * from outside) and what the CPU read from outside reads the same again
 * (the board's part, loop_begin/loop_found), the same `period` cycles repeat
 * from here, as long as those reads stay the same and nothing comes from
 * outside: the CPU ends any run where stepping would. Within a run nothing
 * comes from outside; across runs the board checks (s16_mcu.c). The
 * snapshot is taken at the target of a jump back of at least LOOP_BACK
 * bytes; a failed comparison skips the next 1, 2, 4 ... 64 such jumps. */
#ifndef MCS51_NO_LOOP_SKIP
#define LOOP_BACK 16
#define CPU_STATE offsetof(mcs51_t, icount)
_Static_assert(CPU_STATE + MCS51_EXT_MAX <= MCS51_LOOP_SNAP, "MCS51_LOOP_SNAP");

static int S16_HOT(loop_check)(mcs51_t *cpu)
{
    if (cpu->loop_wait)
    {
        cpu->loop_wait--;
        return 0;
    }
    const u32 now = cpu->clock - (u32)cpu->icount;
    if (cpu->loop_valid && cpu->pc == cpu->loop_pc)
    {
        u8 ext[MCS51_EXT_MAX];
        const int n = cpu->ext_state(cpu->user, ext);
        const u32 period = now - cpu->loop_at;
        cpu->loop_valid = 0;
        if (cpu->effects == cpu->loop_effects && period > 0 && period < 0x10000 &&
            !memcmp(cpu->loop_snap, cpu, CPU_STATE) && !memcmp(cpu->loop_snap + CPU_STATE, ext, (size_t)n))
        {
            cpu->loop_backoff = 0;
            if (cpu->loop_found && cpu->loop_found(cpu->user, (int)period))
                return 1;
            const int k = (cpu->icount - 1) / (int)period;
            if (k > 0)
                burn_fast(cpu, k * (int)period);
            return 0;
        }
        cpu->loop_backoff = (u8)(cpu->loop_backoff ? (cpu->loop_backoff < 64 ? cpu->loop_backoff * 2 : 64) : 1);
        cpu->loop_wait = cpu->loop_backoff;
        return 0;
    }
    memcpy(cpu->loop_snap, cpu, CPU_STATE);
    cpu->ext_state(cpu->user, cpu->loop_snap + CPU_STATE);
    cpu->loop_pc = cpu->pc;
    cpu->loop_at = now;
    cpu->loop_effects = cpu->effects;
    cpu->loop_valid = 1;
    if (cpu->loop_begin)
        cpu->loop_begin(cpu->user);
    return 0;
}
#endif
#endif

int S16_HOT(mcs51_burn)(mcs51_t *cpu, int cycles)
{
#ifndef MCS51_NO_FAST_BURN
    return burn_fast(cpu, cycles);
#else
    (void)cpu;
    (void)cycles;
    return 0;
#endif
}

void S16_HOT(mcs51_run)(mcs51_t *cpu, int cycles)
{
    cpu->icount += cycles;
    cpu->clock += (u32)cycles;
    while (cpu->icount > 0)
    {
        mcs51_step(cpu);
#if !defined(MCS51_NO_FAST_BURN) && !defined(MCS51_NO_IDLE_SKIP)
        if (cpu->icount <= 0)
            break;
        if (cpu->pc == cpu->ppc)
            idle_skip(cpu);
#ifndef MCS51_NO_LOOP_SKIP
        else if (cpu->pc + LOOP_BACK <= cpu->ppc && cpu->ext_state && !cpu->loop_off && loop_check(cpu))
            return;
#endif
#endif
    }
}

void mcs51_init(mcs51_t *cpu, const uint8_t *rom, uint32_t rom_size)
{
    memset(cpu, 0, sizeof(*cpu));
    cpu->rom = rom;
    cpu->rom_size = rom_size > 0x10000 ? 0x10000 : rom_size;
    cpu->cur_irq_prio = -1;
    cpu->sp = 7;
    cpu->uart.txd = 1;
}

/* Reset registers to the initial values */
void mcs51_reset(mcs51_t *cpu)
{
    cpu->loop_valid = 0;
    cpu->effects++;
    cpu->last_line_state = 0;
    cpu->t0_cnt = 0;
    cpu->t1_cnt = 0;

    /* Flag as NO IRQ in Progress */
    cpu->irq_active = 0;
    cpu->cur_irq_prio = -1;
    cpu->last_op = 0;
    cpu->last_bit = 0;
    cpu->irq_delayed = 0;

    /* these are all defined reset states */
    cpu->rwm = 0;
    cpu->ppc = cpu->pc;
    cpu->pc = 0;
    cpu->sp = 7;
    cpu->psw = 0;
    cpu->acc = 0;
    cpu->dptr = 0;
    cpu->b = 0;
    cpu->ip = 0;
    cpu->ie = 0;
    cpu->scon = 0;
    cpu->tcon = 0;
    cpu->tmod = 0;
    cpu->pcon = 0;
    cpu->th1 = 0;
    cpu->th0 = 0;
    cpu->tl1 = 0;
    cpu->tl0 = 0;

    /* Set up the UART first: p3_w() ANDs TxD into P3.1, so it must already be idle. */
    cpu->uart.data_out = 0;
    cpu->uart.data_in = 0;
    cpu->uart.rx_clk = 0;
    cpu->uart.tx_clk = 0;
    cpu->uart.txbit = SIO_IDLE;
    cpu->uart.txd = 1;
    cpu->uart.rxbit = SIO_IDLE;
    cpu->uart.rxb8 = 0;
    cpu->uart.smod_div = 0;

    /* set the port configurations to all 1's */
    p3_w(cpu, 0xff);
    sfr_w(cpu, 0xa0, 0xff);
    sfr_w(cpu, 0x90, 0xff);
    sfr_w(cpu, 0x80, 0xff);
}
