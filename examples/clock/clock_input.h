/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
#ifndef CLOCK_INPUT_H
#define CLOCK_INPUT_H
/* Input of the HVS clock (from hvs_clock_input.h of the HVS2 clock, same
 * button/key pairing rules), for hvs.library 3:
 *  - one draggable rectangle (the clock), hit test on the position on screen;
 *  - left click: drag + bring to front; right click: send to back (new: the
 *    library has Z); Escape after a click on the clock: close.
 * Called by the commodity filter under Forbid-like exclusion; only scalars. */
typedef struct {
    int x, y;              /* wanted position (display pixels) */
    int vx, vy, w, h;      /* position on screen (last committed) and size */
    int held, dx, dy;
    unsigned ready, dirty, closing, buttons, seen_buttons, keys, seen_keys, focus;
    unsigned order;        /* 1 front, 2 back: request for the main loop */
    int sx_num, sx_den, sy_num, sy_den;   /* mouse -> display scaling */
} ClockInput;

static int clock_hit(const ClockInput *s, int x, int y)
{ return x >= s->vx && x < s->vx + s->w && y >= s->vy && y < s->vy + s->h; }

static void clock_map(const ClockInput *s, int *x, int *y)
{ *x = *x * s->sx_num / s->sx_den; *y = *y * s->sy_num / s->sy_den; }

static void clock_input_move(ClockInput *s, int x, int y)
{
    int nx, ny;
    if (s->held < 0 || s->closing) return;
    nx = x - s->dx; ny = y - s->dy;        /* may cross any edge: the library clips */
    if (nx == s->x && ny == s->y) return;
    s->x = nx; s->y = ny; s->dirty = 1;
}

static int clock_input_button(ClockInput *s, int button, int down, int x, int y)
{
    unsigned captured, bit = 1u << (unsigned)button;
    if (!down) {
        captured = s->buttons & bit; s->buttons &= ~bit; s->seen_buttons &= ~bit;
        if (captured && button == 0) { clock_input_move(s, x, y); s->held = -1; }
        return captured != 0;
    }
    if (s->seen_buttons & bit) return (s->buttons & bit) != 0;
    s->seen_buttons |= bit;
    if (!s->ready || !clock_hit(s, x, y)) { s->focus = 0; return 0; }
    s->buttons |= bit;                      /* the pair belongs to the clock */
    if (s->closing) return 1;
    s->focus = 1;
    if (button == 0) { s->held = 0; s->dx = x - s->vx; s->dy = y - s->vy; s->order = 1; }
    if (button == 1) s->order = 2;
    return 1;
}

static int clock_input_key(ClockInput *s, unsigned code, int repeat)
{
    unsigned key = code & 127u, bit = 1u, owned;
    if (key != 0x45) return 0;              /* Escape */
    if (code & 128u) { owned = s->keys & bit; s->keys &= ~bit; s->seen_keys &= ~bit; return owned != 0; }
    if (repeat || (s->seen_keys & bit)) return (s->keys & bit) != 0;
    s->seen_keys |= bit;
    if (!s->focus || s->closing) return 0;
    s->keys |= bit; s->closing = 1;
    return 1;
}

/* Workbench may see a held button only if its down edge was forwarded. */
static unsigned clock_forwarded_buttons(const ClockInput *s) { return s->seen_buttons & ~s->buttons & 7u; }
#endif
