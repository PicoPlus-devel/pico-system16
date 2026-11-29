// license:BSD-3-Clause
// copyright-holders:Steve Ellenoff, Manuel Abadia, Couriersud
/*
 * Intel MCS-51 CPU core: the plain 8051/8751 (i8751: 4 KB internal program
 * ROM, 128 bytes of internal RAM, the 8051 SFRs, timers 0 and 1, INT0/INT1,
 * the serial port).
 *
 * A port of MAME's src/devices/cpu/mcs51 (i8051.cpp, mcs51ops.cpp; MAME
 * commit ea0662dec1316990a89ded890d4f6a11bb24797e) to plain C. Instruction
 * semantics, cycle counts, SFR side effects, the timers, the serial port and
 * the interrupt logic (priorities, the one-cycle polling latency, the JB INT0
 * hack) are MAME's mcs51_cpu_device with the i8751's configuration. Dropped:
 * the device framework, save states, the debugger, the 8052 and later
 * variants (timer 2, IPH, the upper 128 bytes of RAM, idle/power-down, the
 * DS5002FP), and MAME's HOLD_LINE (the interrupt acknowledge that clears a
 * held line).
 *
 * Cycles are machine cycles (the oscillator divided by 12). An instruction
 * always runs to its end, the budget is checked between instructions, and
 * the overshoot is carried into the next mcs51_run() through icount.
 *
 * Memory: the program ROM is read directly (addresses at or above rom_size
 * read 0, as MAME's unmapped program space does). Internal RAM, SFRs and the
 * register banks live in the state. MOVX goes to xdata_r/xdata_w with a
 * 16-bit address: DPTR, or for MOVX @Ri the register in the low byte and the
 * P2 latch in the high byte (MAME's external_ram_iaddr). Ports P0-P3 are read
 * through port_r (instructions that read-modify-write a port read the latch
 * instead, as MAME's m_rwm) and written through port_w.
 *
 * Use: mcs51_init(), fill in the callbacks and user, then mcs51_reset()
 * (the reset writes FF to the four ports, through port_w).
 */
#ifndef MCS51_H
#define MCS51_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The board build defines S16_HOT to place the hot code in SRAM, and
 * S16_RODATA for the core's two 256-byte tables. */
#ifndef S16_HOT
#define S16_HOT(f) f
#endif
#ifndef S16_RODATA
#define S16_RODATA
#endif

/* Input lines (MAME's numbering). INT0/INT1 are active low on the pins:
 * state 1 = asserted = the pin is low. T0/T1 count rising edges of state. */
enum
{
    MCS51_INT0_LINE = 0, /* P3.2 */
    MCS51_INT1_LINE = 1, /* P3.3 */
    MCS51_T0_LINE = 2,   /* P3.4, timer 0 external input */
    MCS51_T1_LINE = 3    /* P3.5, timer 1 external input */
};

/* the loop skip's snapshot: the CPU state (the part of mcs51_t before
 * icount, 200 bytes) and the board's (MCS51_EXT_MAX) */
#define MCS51_EXT_MAX 64
#define MCS51_LOOP_SNAP 272

typedef struct mcs51_uart
{
    uint8_t data_out; /* byte being sent */
    uint8_t data_in;  /* byte being received */
    uint8_t txbit;    /* transmitter state (SIO_* in mcs51.c) */
    uint8_t txd;      /* TxD output, ANDed into P3.1 */
    uint8_t rxbit;    /* receiver state */
    uint8_t rxb8;     /* received 9th bit */
    int32_t smod_div; /* timer 1 overflows divided by 2 unless SMOD */
    int32_t rx_clk;   /* receive clock, a bit every 16 */
    int32_t tx_clk;   /* transmit clock, a bit every 16 */
} mcs51_uart_t;

typedef struct mcs51
{
    /* registers and SFRs */
    uint16_t pc;
    uint16_t ppc; /* the PC of the last instruction */
    uint16_t dptr;
    uint8_t acc, psw, b, sp;
    uint8_t pcon, tcon, tmod, scon, sbuf, ie, ip;
    uint8_t p0, p1, p2, p3; /* port latches */
    uint8_t tl0, tl1, th0, th1;
    uint8_t iram[128]; /* internal RAM; R0-R7 are its first 32 bytes */

    /* interrupts and inputs */
    uint32_t last_line_state; /* bit n: input line n asserted */
    int32_t t0_cnt, t1_cnt;   /* T0/T1 edges not yet counted */
    int8_t cur_irq_prio;      /* priority being serviced, -1 if none */
    uint8_t irq_active;       /* bit n: an interrupt of priority n is in service */
    uint16_t irq_delayed;     /* sources left out of the next poll */
    uint8_t last_op, last_bit; /* for MAME's JB INT0/INT1 hack */
    uint8_t rwm;               /* in a read-modify-write instruction */
    uint8_t forced_inputs[4];  /* port bits read as input even with a 0 latch (CMOS parts); 0 */
    mcs51_uart_t uart;

    int32_t icount; /* machine cycles left in the current run; may end negative */

    /* program ROM */
    const uint8_t *rom;
    uint32_t rom_size;

    /* the board; a NULL read callback reads FF (ports) or 0 (xdata), as MAME's defaults */
    uint8_t (*xdata_r)(void *user, uint16_t addr);
    void (*xdata_w)(void *user, uint16_t addr, uint8_t data);
    uint8_t (*port_r)(void *user, int port);
    void (*port_w)(void *user, int port, uint8_t data);
    void *user;

    /* pico-system16: the loop skip (mcs51_run, see mcs51.c). It is on when
     * the board gives ext_state. The board adds 1 to effects for every
     * access with an effect outside the CPU and the state ext_state copies
     * (a write elsewhere, a read with a side effect), and for every change
     * from outside (a write of the other CPU to that state, say); the CPU
     * adds 1 for every interrupt taken. */
    uint32_t effects;
    /* copies the board state the CPU's accesses read and write (at most
     * MCS51_EXT_MAX bytes, the same length every time); returns the length */
    int (*ext_state)(void *user, uint8_t *buf);
    /* a snapshot was taken: what the board records of the CPU's reads from
     * outside (memory of the other CPU, inputs) starts again */
    void (*loop_begin)(void *user);
    /* the state came back unchanged after `period` cycles with no effects:
     * return 1 to have mcs51_run() return at once (the board then takes the
     * repetitions, see s16_mcu.c), 0 to have the repetitions to the end of
     * this run taken at once */
    int (*loop_found)(void *user, int period);
    uint32_t clock; /* the cycles given to mcs51_run() so far (wraps) */
    uint32_t loop_at, loop_effects;
    uint16_t loop_pc;
    uint8_t loop_valid, loop_wait, loop_backoff, loop_off;
    uint8_t loop_snap[MCS51_LOOP_SNAP];
} mcs51_t;

/* Clears the whole state (internal RAM included) and sets the ROM; rom_size
 * is clamped to 64 KB. The callbacks are left NULL for the caller to fill in. */
void mcs51_init(mcs51_t *cpu, const uint8_t *rom, uint32_t rom_size);

/* MAME's device_reset(): registers to their reset values, ports to FF
 * (written through port_w), input lines considered clear, interrupt state
 * cleared. Internal RAM, SBUF and icount are kept. */
void mcs51_reset(mcs51_t *cpu);

/* Runs for at least `cycles` machine cycles; the overshoot (at most 5) is
 * carried into the next call through icount. */
void mcs51_run(mcs51_t *cpu, int cycles);

/* One step of MAME's execute loop: the interrupt poll (and the LCALL to a
 * vector if one is taken), one instruction, its cycles. Returns the machine
 * cycles used, which are also taken off icount. */
int mcs51_step(mcs51_t *cpu);

/* Takes `cycles` at once, as the cycles of instructions that change nothing
 * but the timers would be (the board's loop skip), when no timer overflows in
 * them and the serial port is idle. Returns 0, having changed nothing, when
 * it cannot. */
int mcs51_burn(mcs51_t *cpu, int cycles);

/* Input line `line` (MCS51_*_LINE), state 0 = clear, else asserted. As
 * MAME's execute_set_input(): with IT0/IT1 set (edge), IE0/IE1 is set on a
 * clear->asserted transition; with IT0/IT1 clear (level), asserting sets
 * IE0/IE1 and clearing clears it. Call it between runs. */
void mcs51_set_irq_line(mcs51_t *cpu, int line, int state);

/* debugging */
static inline uint16_t mcs51_get_pc(const mcs51_t *cpu)
{
    return cpu->pc;
}
/* R0-R7 of the selected register bank */
static inline uint8_t mcs51_get_r(const mcs51_t *cpu, int n)
{
    return cpu->iram[(n & 7) | (cpu->psw & 0x18)];
}
/* An SFR (0x80-0xFF) without side effects: ports give their latch,
 * unimplemented SFRs 0. */
uint8_t mcs51_peek_sfr(const mcs51_t *cpu, uint8_t addr);
/* Internal data memory as @Ri sees it: 0x80-0xFF read 0 on the 8751. */
static inline uint8_t mcs51_peek_idata(const mcs51_t *cpu, uint8_t addr)
{
    return addr < 0x80 ? cpu->iram[addr] : 0;
}

#ifdef __cplusplus
}
#endif

#endif
