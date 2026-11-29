/*
 * NEC uPD7759 ADPCM speech processor, after MAME's sound/upd7759.cpp
 * (license BSD-3-Clause, copyright-holders Juergen Buchmueller, Mike
 * Balfour, Howie Cohen, Olivier Galibert, Aaron Giles).
 *
 * Master (stand-alone) mode: the chip plays the samples of its own ROM
 * (128 KB at most) by number. MAME's chip makes a stream at clock / 4 and
 * resamples it; here the state machine runs at the output rate, which holds
 * the chip's sample between its steps as MAME's stream does.
 *
 * Slave mode (pico-system16): the host CPU feeds the data through the port,
 * a byte each time the chip raises DRQ. The chip's steps are then timed by
 * the board (MAME's drq_update timer): upd7759_slave_step at the time
 * `timer_clocks` clocks after the last step, while `timer_on`; the output
 * holds the sample between them.
 */
#ifndef UPD7759_H
#define UPD7759_H

#include <stdint.h>

typedef struct
{
    const uint8_t *rom;
    uint32_t rom_mask;

    /* the clock against the output rate: 12.20 clocks per output sample */
    uint32_t pos, step;

    uint8_t fifo_in;   /* the data port */
    uint8_t reset;     /* /RESET, 1 = running */
    uint8_t start;     /* /ST */
    uint8_t state;
    int32_t clocks_left;
    uint16_t nibbles_left;
    uint8_t repeat_count;
    int8_t post_drq_state;
    int32_t post_drq_clocks;
    uint8_t req_sample, last_sample;
    uint8_t block_header, sample_rate;
    uint8_t first_valid_header;
    uint8_t drq;
    uint32_t offset, repeat_offset;
    int8_t adpcm_state;
    uint8_t adpcm_data;
    int16_t sample; /* 9 bits and a sign: MAME's full scale is 256 */

    uint8_t md;    /* the /MD pin: 1 stand-alone, 0 slave */
    uint8_t slave; /* the mode */
    /* slave mode: the next step, in clocks after the last one */
    uint8_t timer_on;
    int32_t timer_clocks;
} upd7759_t;

void upd7759_init(upd7759_t *u, const uint8_t *rom, uint32_t rom_size, uint32_t clock, uint32_t samplerate);

/* The chip's reset (MAME's device_reset); the pins keep their levels. */
void upd7759_reset(upd7759_t *u);

/* The pins: /RESET (low resets the chip), /ST (a falling edge starts the
 * sample on the data port), the data port. */
void upd7759_reset_w(upd7759_t *u, int state);
void upd7759_start_w(upd7759_t *u, int state);
void upd7759_port_w(upd7759_t *u, uint8_t data);

/* The /MD pin: a falling edge while the chip is idle (and not reset)
 * starts slave mode: then the first step is due at once (timer_on, 0
 * clocks). */
void upd7759_md_w(upd7759_t *u, int state);

/* Slave mode: the step the timer was set for (MAME's drq_update). Returns 1
 * when DRQ rose (the host's NMI on the board). */
int upd7759_slave_step(upd7759_t *u);

/* /BUSY: 1 when the chip is idle. */
int upd7759_busy_r(const upd7759_t *u);

/* n output samples of the chip's own scale (+-256 at most), added to out. */
void upd7759_render(upd7759_t *u, int32_t *out, int n);

#endif
