/*
 * The controllers onto the cabinet; see s16_input.h. From pico-salamander's
 * sal_input.c (after pico-1943's c1943_input.c).
 */
#include "s16_input.h"

#include "s16.h"

/* A coin switch is a pulse: held this many frames. */
#define COIN_FRAMES 6

void s16_pads_reset(s16_pads_t *s)
{
    s->prev = s->prev2 = ~0u;
    s->select_used = s->select2_used = 1;
    s->coin = s->coin2 = 0;
    s->wait_release = 1;
}

static uint32_t player(uint32_t pad, int rapid_a, int rapid_phase, int xy_b3)
{
    uint32_t in = 0;
    if (pad & S16_PAD_RIGHT)
        in |= S16_IN_RIGHT;
    if (pad & S16_PAD_LEFT)
        in |= S16_IN_LEFT;
    if (pad & S16_PAD_DOWN)
        in |= S16_IN_DOWN;
    if (pad & S16_PAD_UP)
        in |= S16_IN_UP;
    if ((pad & S16_PAD_A) && (!rapid_a || rapid_phase))
        in |= S16_IN_B1;
    if (pad & S16_PAD_B)
        in |= S16_IN_B2;
    if (pad & (S16_PAD_X | S16_PAD_Y))
        in |= xy_b3 ? S16_IN_B3 : S16_IN_B1;
    return in;
}

uint32_t s16_pads_map(s16_pads_t *s, uint32_t p1, uint32_t p2, int rapid_a, int *settings, int *fps)
{
    const uint32_t combo = S16_PAD_SELECT | S16_PAD_START;
    const uint32_t pushed = p1 & ~s->prev;
    s->frame++;
    *settings = (p1 & combo) == combo && (s->prev & combo) != combo;
    *fps = (p1 & S16_PAD_START) && (pushed & S16_PAD_A);

    if (p1 & S16_PAD_SELECT)
    {
        if (p1 & ~(uint32_t)S16_PAD_SELECT)
            s->select_used = 1;
    }
    else if (s->prev & S16_PAD_SELECT)
    {
        if (!s->select_used)
            s->coin = COIN_FRAMES;
        s->select_used = 0;
    }
    if (pushed & S16_PAD_COIN)
        s->coin = COIN_FRAMES;
    /* the second controller's SELECT: a coin in the second slot */
    if (p2 & S16_PAD_SELECT)
    {
        if (p2 & ~(uint32_t)S16_PAD_SELECT)
            s->select2_used = 1;
    }
    else if (s->prev2 & S16_PAD_SELECT)
    {
        if (!s->select2_used)
            s->coin2 = COIN_FRAMES;
        s->select2_used = 0;
    }
    s->prev = p1;
    s->prev2 = p2;

    if (s->wait_release)
    {
        s->wait_release = (p1 | p2) != 0;
        s->coin = s->coin2 = 0;
        return 0;
    }

    uint32_t in = 0;
    if (s->coin > 0)
    {
        s->coin--;
        in |= S16_IN_COIN1;
    }
    if (s->coin2 > 0)
    {
        s->coin2--;
        in |= S16_IN_COIN2;
    }
    if (p1 & S16_PAD_SELECT)
        return in; /* a modifier combination, not game input */
    if (p2 & S16_PAD_SELECT)
        p2 = 0; /* the same on the second controller */

    const int rapid_phase = (s->frame & 4) != 0;
    if ((p1 & S16_PAD_START) && !(p1 & S16_PAD_A))
        in |= S16_IN_START1;
    if ((p2 & S16_PAD_START) || (p1 & S16_PAD_START2))
        in |= S16_IN_START2;
    /* while START is held, A toggles the frame rate rather than shoots */
    in |= player((p1 & S16_PAD_START) ? (p1 & ~(uint32_t)S16_PAD_A) : p1, rapid_a, rapid_phase, s->xy_b3);
    in |= S16_IN_P2(player(p2, rapid_a, rapid_phase, s->xy_b3));
    return in;
}
