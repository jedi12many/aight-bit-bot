/*
 * facey77: falling code, with the face showing through it. The face is drawn as
 * usual into a hidden "shadow" screen; each frame the shadow decides which rain
 * cells light up. No C64 calls, so it also runs on a PC.
 *
 * Needs RAIN_SCREEN and RAIN_COLOUR (the real screen) defined first.
 */
#include <stdint.h>

#define CELLS 840                   /* 40 x 21: the rows above the text */
#define PAGES 4

/* not static: compose.s reads these */
uint8_t shadow[CELLS], shadow_colour[CELLS];
uint8_t rain[CELLS], shade[CELLS], order[CELLS];
static int8_t head[40];
static uint8_t wait[40], speed[40], length[40];
uint8_t reveal;                     /* 0: only rain, 16: the whole face */
static uint8_t rain_page, rain_half;
static const uint16_t row_start[21] = {
    0, 40, 80, 120, 160, 200, 240, 280, 320, 360, 400,
    440, 480, 520, 560, 600, 640, 680, 720, 760, 800
};

/* head, body, tail for each colour theme: green, cyan, red, purple */
static const uint8_t rain_colours[5][3] = {
    { 1, 13, 5 }, { 1, 3, 6 }, { 1, 10, 2 }, { 1, 4, 6 },
    { 12, 11, 11 }                  /* dim grey: behind the dance, not competing with it */
};
#define RAIN_DIM 4
/* face colour by mood, chosen to stand out from the rain */
static const uint8_t neon[6] = { 3, 7, 14, 10, 1, 4 };

static uint8_t seed = 0x5b;

/* 8-bit shift register: cheap enough to call for every drop */
static uint8_t dice(void)
{
    seed = (seed << 1) ^ (seed & 0x80 ? 0x1d : 0);
    return seed;
}

/* digits, letters and line graphics */
static const uint8_t glyphs[32] = {
    48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 1, 5, 11, 14, 18, 20,
    23, 24, 25, 26, 64, 66, 81, 87, 90, 91, 93, 102, 107, 115, 42, 61
};

static void matrix_init(void)
{
    uint16_t i;
    uint8_t x, y;

    for (i = 0, y = 0; y < 21; ++y)
        for (x = 0; x < 40; ++x, ++i) {
            shadow[i] = rain[i] = 32;
            shadow_colour[i] = shade[i] = 0;
            order[i] = (uint8_t)(x * 7 + y * 13) & 15;
        }
    for (x = 0; x < 40; ++x) {
        head[x] = -(int8_t)(dice() & 31);
        speed[x] = 1 + (dice() & 1);
        wait[x] = speed[x];
        length[x] = 5 + (dice() & 7);
    }
    reveal = 0;
}

/* one falling column moves down a row */
static void fall(uint8_t x, const uint8_t *c)
{
    static int8_t y, t;
    static uint16_t at;

    y = ++head[x];
    if (y >= 0 && y <= 20) {
        at = row_start[y] + x;
        rain[at] = glyphs[dice() & 31];
        shade[at] = c[0];
    }
    t = y - 1;
    if (t >= 0 && t <= 20)
        shade[row_start[t] + x] = c[1];
    t = y - 4;
    if (t >= 0 && t <= 20)
        shade[row_start[t] + x] = c[2];
    t = y - length[x];
    if (t >= 0 && t <= 20)
        rain[row_start[t] + x] = 32;
    if (t > 20) {
        head[x] = -(int8_t)(dice() & 15);
        speed[x] = wait[x] = 1 + (dice() & 1);
        length[x] = 5 + (dice() & 7);
    }
}

/* half the columns each call, so no single frame is long */
static void rain_step(uint8_t theme)
{
    static uint8_t x;

    for (x = rain_half; x < 40; x += 2) {
        if (--wait[x])
            continue;
        wait[x] = speed[x];
        fall(x, rain_colours[theme]);
    }
    rain_half ^= 1;
}

#ifdef __CC65__
void __fastcall__ compose_page(uint8_t page);
#else
static void compose_page(uint8_t page)
{
    uint16_t i = page * 256u, end = i + 256 < CELLS ? i + 256 : CELLS;
    uint8_t m;

    for (; i < end; ++i) {
        m = shadow[i];
        if (m != 32 && (m != 160 || order[i] < reveal)) {
            if (m == 160) {
                m = rain[i];
                m = m == 32 ? 160 + (i & 7) : m | 128;
            }
            RAIN_SCREEN[i] = m;
            RAIN_COLOUR[i] = shadow_colour[i];
        } else {
            RAIN_SCREEN[i] = rain[i];
            RAIN_COLOUR[i] = shade[i];
        }
    }
}
#endif

/* redraw a quarter of the screen */
static void compose(void)
{
    compose_page(rain_page);
    rain_page = (rain_page + 1) % PAGES;
}
