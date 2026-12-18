/*
 * The face, drawn with solid blocks into screen and colour RAM. Plain C with no
 * C64 calls, so it can also be rendered on a PC to check the layout.
 */
#include <stdint.h>

#ifndef SCREEN
#define SCREEN ((uint8_t *)0x0400)
#define COLOUR ((uint8_t *)0xd800)
#endif

enum { NEUTRAL, HAPPY, SAD, ANNOYED, SURPRISED, THINKING, MOODS };

static const uint8_t mood_colour[MOODS] = { 3, 13, 14, 10, 1, 7 };
static uint8_t tint;            /* a theme's single colour, 0 for mood colours */

static const uint8_t *palette = mood_colour;

#define SHADE(mood) (tint ? tint : palette[mood])

enum { FX_NONE, FX_FIREWORKS, FX_HEARTS, FX_SPARKLE, FX_GLITCH, FX_SLEEP, FXS };

/* left brow, one row per column, outer end first; the right brow mirrors it */
static const uint8_t brows[MOODS][6] = {
    { 5, 5, 5, 5, 5, 5 },
    { 5, 4, 4, 4, 4, 5 },
    { 6, 6, 5, 5, 4, 4 },
    { 4, 4, 5, 5, 6, 6 },
    { 3, 3, 3, 3, 3, 3 },
    { 4, 3, 3, 3, 4, 4 }
};

#ifdef __CC65__
/* fill.s does the work: set the six numbers, then call it */
uint8_t f_x, f_y, f_w, f_h, f_code, f_col;
void fill_go(void);
void cell_go(void);

static void fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                 uint8_t code, uint8_t colour)
{
    f_x = x;
    f_y = y;
    f_w = w;
    f_h = h;
    f_code = code;
    f_col = colour;
    fill_go();
}
#else
static void fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                 uint8_t code, uint8_t colour)
{
    uint8_t i, j;
    uint16_t at = (uint16_t)y * 40 + x;

    for (j = 0; j < h; ++j, at += 40)
        for (i = 0; i < w; ++i) {
            SCREEN[at + i] = code;
            COLOUR[at + i] = colour;
        }
}
#endif

#define BLOCK(x, y, w, h, c) fill(x, y, w, h, 160, c)
#define CLEAR(x, y, w, h)    fill(x, y, w, h, 32, 0)

/* look: 0 left, 1 centre, 2 right */
static void draw_eyes(uint8_t mood, uint8_t look, uint8_t shut)
{
    uint8_t e, x, c = SHADE(mood);
    uint8_t top = mood == ANNOYED ? 9 : 8;
    uint8_t height = mood == ANNOYED ? 3 : 5;
    uint8_t py = mood == THINKING ? 8 : 10;

    for (e = 0; e < 2; ++e) {
        x = e ? 25 : 9;
        CLEAR(x, 8, 6, 5);
        if (shut) {
            BLOCK(x, 10, 6, 1, c);
        } else {
            BLOCK(x, top, 6, height, c);
            CLEAR(x + look * 2, py, 2, 2);
        }
    }
}

static void draw_brows(uint8_t mood)
{
    uint8_t i;

    CLEAR(9, 3, 22, 4);
    for (i = 0; i < 6; ++i) {
        BLOCK(9 + i, brows[mood][i], 1, 1, SHADE(mood));
        /* thinking raises one brow only */
        BLOCK(30 - i, mood == THINKING ? 5 : brows[mood][i], 1, 1,
              SHADE(mood));
    }
}

/* open: 0 at rest, 1..3 talking */
static void draw_mouth(uint8_t mood, uint8_t open)
{
    uint8_t c = SHADE(mood);

    CLEAR(13, 14, 14, 7);
    if (!open && mood == SURPRISED)
        open = 2;
    if (open) {
        BLOCK(15, 17 - open, 10, open * 2 + 1, c);
        CLEAR(16, 18 - open, 8, open * 2 - 1);
    } else if (mood == HAPPY) {
        BLOCK(14, 16, 2, 1, c);
        BLOCK(24, 16, 2, 1, c);
        BLOCK(16, 17, 8, 1, c);
    } else if (mood == SAD || mood == ANNOYED) {
        BLOCK(16, 17, 8, 1, c);
        BLOCK(14, 18, 2, 1, c);
        BLOCK(24, 18, 2, 1, c);
    } else {
        BLOCK(15, 17, 10, 1, c);
    }
}

/* step: 0..6 rows down from under each eye */
static void draw_tears(uint8_t step)
{
    CLEAR(10, 13, 1, 8);
    CLEAR(29, 13, 1, 8);
    BLOCK(10, 13 + step, 1, 2, tint ? tint : 3);
    BLOCK(29, 13 + (step + 3) % 7, 1, 2, tint ? tint : 3);
}

/*
 * Effects live in the margins beside the face (columns 0-8 and 31-39, rows
 * 0-20); only the glitch runs across the face, which the caller redraws after.
 */
static void put(int8_t x, int8_t y, uint8_t code, uint8_t colour)
{
    if (x >= 0 && x < 40 && y >= 0 && y < 21)
        fill(x, y, 1, 1, code, tint ? tint : colour);
}

static void clear_margins(void)
{
    CLEAR(0, 0, 9, 21);
    CLEAR(31, 0, 9, 21);
}

static uint16_t noise = 0xace1;

static uint8_t rnd(void)
{
    noise ^= noise << 7;
    noise ^= noise >> 9;
    noise ^= noise << 8;
    return (uint8_t)noise;
}

static void draw_fx(uint8_t fx, uint8_t step)
{
    static const int8_t dx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static const int8_t dy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    static const uint8_t bright[4] = { 7, 10, 13, 3 };
    uint8_t i, r, side, t, x, y;

    if (fx == FX_GLITCH) {
        for (i = 0; i < 24; ++i) {
            x = rnd() % 40;
            y = rnd() % 21;
            put(x, y, (rnd() & 1) ? 160 : 32, bright[rnd() & 3]);
        }
        return;
    }
    clear_margins();
    if (fx == FX_FIREWORKS) {
        for (side = 0; side < 2; ++side) {
            t = step + side * 4;
            r = t & 7;
            if (r > 4)
                continue;
            x = side ? 35 : 4;
            y = 4 + (t >> 3) * 7 % 13;
            for (i = 0; i < 8; ++i)
                put(x + dx[i] * r, y + dy[i] * r, r < 3 ? 42 : 46,
                    bright[((t >> 3) + side) & 3]);
        }
    } else if (fx == FX_HEARTS) {
        for (i = 0; i < 8; ++i) {
            x = (i & 1) ? 32 + i % 7 : 1 + i % 7;
            y = 20 - (step + i * 5) % 21;
            put(x, y, 83, (i & 2) ? 10 : 2);
        }
    } else if (fx == FX_SPARKLE) {
        for (i = 0; i < 10; ++i) {
            r = i * 37 + (step >> 1) * 11;
            x = (i & 1) ? 31 + r % 9 : r % 9;
            put(x, (uint8_t)(r * 7) % 21, ((step + i) & 2) ? 91 : 46,
                bright[i & 3]);
        }
    } else if (fx == FX_SLEEP) {
        for (i = 0; i < 3; ++i) {
            t = (step / 3 + i * 3) % 9;
            put(31 + t / 2 + i, 10 - t, 26, 14);        /* z */
        }
    }
}
