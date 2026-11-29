/*
 * The 8751 MCU of the protected System 16B sets, on the main CPU's core: it
 * runs in turn with the 68000 (s16.c) and reaches it through the 315-5195
 * memory mapper's registers (its external data space), which raise the
 * 68000's interrupts and read and write its memory. Its INT0 is the vblank;
 * its port 1 reads the SERVICE inputs, and a write to it stalls the 68000
 * (MAME's spin_68k_w).
 */
#ifndef S16_MCU_H
#define S16_MCU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The program (4 KB), or NULL: no 8751. */
void s16_mcu_start(const uint8_t *rom, uint32_t size);
void s16_mcu_reset(void);

/* At the start of a frame. */
void s16_mcu_frame_start(void);

/* Runs the 8751 up to the 68000's cycle `main_cycle` of the frame. */
void s16_mcu_run_to(uint32_t main_cycle);

/* INT0: the vblank. */
void s16_mcu_set_vblank(int state);

/* The mapper's register 3 read by the 68000 (MAME's mcu_int callback, not
 * connected on this board). */
void s16_mcu_clear_int(void);

uint32_t s16_mcu_pc(void);

/* Before the 68000 reads (write 0) or writes (write 1) the mapper's
 * registers: the 8751 brought up to date, when its loop skip has it waiting
 * (see s16_mcu.c). */
void s16_mcu_sync(int write);

/* s16.c: the mapper's registers, as the 8751 reaches them, and the SERVICE
 * inputs (its port 1) */
uint8_t s16_mapper_read_mcu(unsigned offset);
/* returns 1 when the write did more than set the register (the 68000's
 * interrupt or reset, the sound latch, a transfer, a new memory map); a
 * transfer from the 68000's memory (register 5 = 2) returns 0 */
int s16_mapper_write(unsigned offset, uint8_t data);
uint8_t s16_service_port(void);
/* s16.c: the 68000 stalled for `cycles` */
void s16_m68k_stall(int32_t cycles);

#ifdef __cplusplus
}
#endif

#endif
