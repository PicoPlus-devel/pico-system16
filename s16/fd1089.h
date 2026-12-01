/*
 * The Hitachi FD1089A/FD1089B, a 68000 that decrypts what it reads: a port
 * of MAME's src/mame/sega/fd1089.cpp (license BSD-3-Clause,
 * copyright-holders Nicola Salmoria, Andreas Naive, Charles MacDonald).
 *
 * The key (8 KB, the CPU's battery-backed RAM) picks a table for every word
 * from 12 of its address bits: the first 4 KB for opcodes, the second for
 * data. Only 8 of a word's 16 bits are encrypted, and opcodes and data
 * decrypt differently, so the program is decrypted once at load into two
 * copies, as MAME does.
 */
#ifndef FD1089_H
#define FD1089_H

#include <stdint.h>

typedef enum
{
    S16_FD1089A = 1,
    S16_FD1089B = 2
} s16_fd1089_t;

/* Decrypts n words of the program (the 68000's 16-bit words, from address
 * 0): data in place in words, opcodes into opcodes. */
void s16_fd1089_decrypt(s16_fd1089_t type, const uint8_t *key, uint16_t *words, uint16_t *opcodes, uint32_t n);

/* Decrypts n words of the program in place, the first of them word `first`
 * of the program (address 2 * first): as opcodes when opcode is set, else as
 * data. A window of the program at a time, as the flash store builds it;
 * the same words as s16_fd1089_decrypt makes. */
void s16_fd1089_decrypt_range(s16_fd1089_t type, const uint8_t *key, uint16_t *words, uint32_t first, uint32_t n,
                              int opcode);

#endif
