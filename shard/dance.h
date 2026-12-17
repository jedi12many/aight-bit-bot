/*
 * Dance: what facey does while a tune plays. It reads the SID registers that
 * music.s is playing (music_frame) and works out, for each of the three voices,
 * when a note starts and how loud it still is, then shows it:
 *
 *   - an equaliser tower per voice in each margin, with a white cap,
 *   - a melody ticker along the top, one row a voice, coloured by pitch, swept
 *     across by a gap like a playhead,
 *   - the face: its mouth follows the loudness, its eyes dart on each note, the
 *     border flashes and the picture jolts on drums and bass, and the face
 *     changes colour every few beats,
 *   - or, with v, no face at all: rings that grow from the middle on each beat.
 *
 * Plain C like face_draw.h, so it can be tried on a PC. The file that includes it
 * provides music_frame[25], the face's own variables (mood, mouth, look, talking,
 * tint), draw_face(), and dance_border(c), dance_border_rest(), dance_shake(n).
 */

#define TICKER_X 9
#define TICKER_W 22
#define RINGS 2

/* how fast an envelope falls, per interrupt, for each decay or release setting */
static const uint8_t dec_step[16] = { 255, 255, 106, 71, 45, 30, 25, 21, 17, 7, 3, 2, 2, 1, 1, 1 };
static const uint8_t rel_step[16] = { 255, 106, 35, 24, 15, 10, 8, 7, 6, 2, 1, 1, 1, 1, 1, 1 };
/* loudness in sixteenths to rows of tower */
static const uint8_t tower[16] = { 0, 1, 3, 4, 6, 7, 8, 10, 11, 12, 14, 15, 17, 18, 20, 21 };
/* low notes blue, rising through green and yellow to pink */
static const uint8_t pitch_colour[16] = { 6, 6, 14, 14, 3, 3, 13, 13, 7, 7, 8, 8, 10, 10, 4, 4 };
static const uint8_t voice_colour[2][3] = { { 3, 7, 10 }, { 5, 13, 1 } };
static const uint8_t pops[6] = { 3, 7, 10, 13, 14, 4 };     /* the face's colours on the beat */
static const uint8_t jolt[5] = { 0, 1, 3, 2, 4 };           /* sideways, in pixels */

static uint8_t d_level[3], d_gate[3], d_hi[3], d_tower[3];
static uint8_t d_flash, d_shake, d_beat, d_tick, d_mode, d_colours, d_wait;
static uint8_t d_mouth_wait, d_eye_wait, d_head;
static uint8_t d_ring[RINGS], d_ring_colour[RINGS];         /* radius, 0 for none */

/* rows from..to of a tower, in both margins */
static void paint(uint8_t from, uint8_t to, uint8_t left, uint8_t right,
                  uint8_t code, uint8_t colour)
{
    fill(left, from, 2, to - from + 1, code, colour);
    fill(right, from, 2, to - from + 1, code, colour);
}

/* a voice's tower, in each margin; h rows tall, with a white cap */
static void raise(uint8_t v, uint8_t h)
{
    static uint8_t old, left, right;

    old = d_tower[v];
    left = 1 + 3 * v;
    right = 37 - 3 * v;
    if (h > old)                        /* the old cap becomes tower */
        paint(21 - h, old ? 21 - old : 20, left, right, 160, voice_colour[d_colours][v]);
    else if (old > h)
        paint(21 - old, 20 - h, left, right, 32, 0);
    if (h)
        paint(21 - h, 21 - h, left, right, 160, 1);
    d_tower[v] = h;
}

/* the melody ticker sweeps left to right, writing what is sounding now one
 * column at a time with a gap just ahead of it; cheaper than scrolling it */
static void sweep(void)
{
    static uint8_t v, pitch, next;
    static uint16_t at;

    for (v = 0; v < 3; ++v) {
        at = (uint16_t)v * 40 + TICKER_X + d_head;
        if (d_gate[v] && d_level[v] > 24) {
            pitch = d_hi[v] >> 3;
            SCREEN[at] = 160;
            COLOUR[at] = pitch_colour[pitch > 15 ? 15 : pitch];
        } else {
            SCREEN[at] = 32;
            COLOUR[at] = 0;
        }
    }
    next = d_head + 1 == TICKER_W ? 0 : d_head + 1;
    fill(TICKER_X + next, 0, 1, 3, 32, 0);         /* the gap ahead */
    d_head = next;
}

/* a rectangle round the middle of the face's space; colour 0 rubs it out */
static void ring(uint8_t r, uint8_t colour)
{
    static uint8_t wide, code;

    wide = r + (r >> 2) + 1;
    if (wide > 10)
        wide = 10;
    code = colour ? 160 : 32;
    fill(20 - wide, 12 - r, 2 * wide + 1, 1, code, colour);
    fill(20 - wide, 12 + r, 2 * wide + 1, 1, code, colour);
    fill(20 - wide, 13 - r, 1, 2 * r - 1, code, colour);
    fill(20 + wide, 13 - r, 1, 2 * r - 1, code, colour);
}

/* 0: the face, 1: rings */
static void dance_mode(uint8_t m)
{
    static uint8_t i;

    if (m == d_mode)
        return;
    d_mode = m;
    for (i = 0; i < RINGS; ++i)
        d_ring[i] = 0;
    if (m)
        CLEAR(9, 3, 22, 18);
    else
        draw_face();
}

static void dance_begin(uint8_t colours)
{
    static uint8_t v;

    d_colours = colours;
    for (v = 0; v < 3; ++v)
        d_level[v] = d_gate[v] = d_hi[v] = d_tower[v] = d_ring[v] = 0;
    d_flash = d_shake = d_beat = d_tick = d_mode = d_wait = 0;
    d_mouth_wait = d_eye_wait = d_head = 0;
    clear_margins();
    CLEAR(TICKER_X, 0, TICKER_W, 3);
}

static void dance_end(void)
{
    clear_margins();
    CLEAR(TICKER_X, 0, TICKER_W, 3);
    d_mode = 0;
    dance_shake(0);
    dance_border_rest();
}

/* once an interrupt's worth of time: read the registers and move things */
static void dance_step(void)
{
    static uint8_t v, hit, note, loudest, ctrl, gate, hi, target, step, open, i;
    static const uint8_t *r;

    hit = note = loudest = 0;
    for (v = 0; v < 3; ++v) {
        r = music_frame + v * 7;
        ctrl = r[4];
        gate = ctrl & 1;
        hi = r[1];
        if (gate && !d_gate[v]) {                   /* a note starts */
            d_level[v] = 255;
            note |= 1 << v;
            if ((ctrl & 0x80) || hi < 0x10)         /* drums, or something low */
                hit = 1;
        } else if (gate && hi != d_hi[v] && d_level[v] < 200) {
            d_level[v] = 200;                       /* an arpeggio step */
        }
        d_gate[v] = gate;
        d_hi[v] = hi;
        if (gate) {
            target = (r[6] >> 4) * 17;              /* where the sustain holds it */
            step = dec_step[r[5] & 15];
            if (d_level[v] > target)
                d_level[v] = d_level[v] - target > step ? d_level[v] - step : target;
        } else {
            step = rel_step[r[6] & 15];
            d_level[v] = d_level[v] > step ? d_level[v] - step : 0;
        }
        if (d_level[v] > loudest)
            loudest = d_level[v];
        if (tower[d_level[v] >> 4] != d_tower[v])
            raise(v, tower[d_level[v] >> 4]);
    }

    if (++d_tick == 3) {
        d_tick = 0;
        sweep();
    }

    if (hit) {
        ++d_beat;
        d_flash = 3;
        dance_border(voice_colour[d_colours][d_beat % 3]);
        d_shake = 4;
        if (d_mode) {
            for (i = 0; i < RINGS; ++i)
                if (!d_ring[i]) {
                    d_ring[i] = 1;
                    d_ring_colour[i] = voice_colour[d_colours][d_beat % 3];
                    ring(1, d_ring_colour[i]);
                    break;
                }
        } else if ((d_beat & 3) == 0) {             /* a new colour every few beats */
            tint = pops[(d_beat >> 2) % 6];
            if (!talking)
                draw_face();
        }
    }
    if (d_flash && !--d_flash)
        dance_border_rest();
    if (d_shake) {
        dance_shake(jolt[d_shake]);
        --d_shake;
    }

    if (d_mode) {
        if (++d_wait >= 4) {
            d_wait = 0;
            for (i = 0; i < RINGS; ++i)
                if (d_ring[i]) {
                    ring(d_ring[i], 0);
                    if (++d_ring[i] > 8)
                        d_ring[i] = 0;
                    else
                        ring(d_ring[i], d_ring_colour[i]);
                }
        }
    } else if (!talking) {
        if (d_mouth_wait)
            --d_mouth_wait;
        if (d_eye_wait)
            --d_eye_wait;
        open = loudest > 192 ? 3 : loudest > 112 ? 2 : loudest > 40 ? 1 : 0;
        if (open != mouth && !d_mouth_wait) {
            d_mouth_wait = 3;                       /* a redraw takes a while */
            mouth = open;
            draw_mouth(mood, open);
        }
        if ((note & 3) && !d_eye_wait) {            /* the tune makes him look about */
            d_eye_wait = 8;
            look = look == 1 ? (d_beat & 1 ? 0 : 2) : 1;
            draw_eyes(mood, look, 0);
        }
    }
}
