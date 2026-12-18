/*
 * Dance: what the screen does while a tune plays. The face steps aside (it only
 * comes back while you talk to him) and one of three scenes takes the screen, all
 * driven by the SID registers that music.s is playing (music_frame):
 *
 *   1  equaliser    thirteen bars, a note lifts the bar for its pitch (and its
 *                   neighbours); white caps hang and fall
 *   2  SID screen   the chip's registers, live: each voice's note, wave, envelope,
 *                   pulse width and level, and the filter
 *   3  aquarium     fish swim, dart on each note and speed up when it is loud;
 *                   bubbles rise from the bottom
 *
 * The v key moves to the next scene. In the rainbow, when nearly every bar
 * reaches the top together (rarely, and never twice in four minutes) a
 * leprechaun pops up and runs away, and once in a long while a unicorn gallops
 * across instead, trailing a rainbow. The l and u keys show them on request. The border flashes on drums and bass.
 *
 * dance_step() is called thirty times a second (every other jiffy): it is the
 * cost of working out the three voices, not of drawing, that decides this.
 *
 * Plain C like face_draw.h, so it can be tried on a PC. The file that includes it
 * provides music_frame[25], talking, listening, waiting, draw_face(), and
 * dance_border(c), dance_border_rest(), dance_shake(n).
 *
 * The scenes use rows 0 to 20 (row 21 is the status line).
 */

#define BARS 13
#define FISH 6
#define BUBS 8
#define WEED 5

/* loudness in sixteenths to rows of bar */
static const uint8_t tower[16] = { 0, 1, 3, 4, 6, 7, 8, 10, 11, 12, 14, 15, 17, 18, 20, 21 };
/* border colour for each voice's beat */
static const uint8_t beat_colour[2][3] = { { 3, 7, 10 }, { 5, 13, 1 } };
static const uint8_t voice_bit[3] = { 1, 2, 4 };
static const uint8_t voice_at[3] = { 0, 7, 14 };
static const uint8_t fish_colour[FISH] = { 8, 7, 3, 10, 14, 13 };
static const uint8_t weed_at[WEED] = { 3, 9, 19, 27, 35 };

static uint8_t d_level[3], d_gate[3], d_hi[3], d_noise[3];
static uint8_t d_dart, d_flash, d_beat, d_mode, d_scene = 1, d_colours, d_idle, d_frame;

static uint8_t eq_h[BARS], eq_cap[BARS], eq_hold[BARS], eq_to[BARS], bar_at[40];
static uint8_t egg, egg_t, egg_wait, egg_y, egg_dir;        /* egg: 0 none, 1 leprechaun, 2 unicorn */
static int egg_x;
static uint16_t d_cool;                                     /* jiffies before another may appear */
static uint8_t fs_x[FISH], fs_y[FISH], fs_dir[FISH], fs_len[FISH], fs_wait[FISH], fs_cnt[FISH];
static uint8_t bb_x[BUBS], bb_y[BUBS];                      /* bb_y 0: free */

/* one cell, by its place in the screen */
#ifdef __CC65__
static void cell(uint8_t x, uint8_t y, uint8_t code, uint8_t colour)
{
    f_x = x;
    f_y = y;
    f_code = code;
    f_col = colour;
    cell_go();
}
#else
static void cell(uint8_t x, uint8_t y, uint8_t code, uint8_t colour)
{
    static uint16_t at;

    at = (uint16_t)y * 40 + x;
    SCREEN[at] = code;
    COLOUR[at] = colour;
}
#endif

/* ---- equaliser: a rainbow, one colour a bar ---- */

static const uint8_t rainbow[BARS] = { 2, 8, 8, 7, 7, 13, 5, 3, 14, 6, 6, 4, 4 };

static uint8_t bar_col(uint8_t i)
{
    return d_colours ? (i & 1 ? 13 : 5) : rainbow[i];
}

/* a bar's cell at height level (1 is the bottom row, 21 the top), two wide */
static void put2(uint8_t x, uint8_t level, uint8_t code, uint8_t colour)
{
    cell(x, 21 - level, code, colour);
    cell(x + 1, 21 - level, code, colour);
}

/* what the equaliser shows at a cell: the creatures draw over it and put it back */
static void restore(uint8_t x, uint8_t y)
{
    static uint8_t i, level;

    i = bar_at[x];
    level = 21 - y;
    if (i == 255 || level > eq_cap[i] || level == 0)
        cell(x, y, 32, 0);
    else if (level <= eq_h[i])
        cell(x, y, 160, bar_col(i));
    else if (level == eq_cap[i])
        cell(x, y, 160, 1);
    else
        cell(x, y, 32, 0);
}

static void eq_aim(uint8_t i, uint8_t h)
{
    if (i < BARS && h > eq_to[i])
        eq_to[i] = h;
}

static void egg_start(uint8_t which);

static void eq_step(void)
{
    static uint8_t v, i, h, idx, x, c, nh, nc, old, changed, full;

    for (i = 0; i < BARS; ++i)
        eq_to[i] = 0;
    for (v = 0; v < 3; ++v) {
        if (d_level[v] < 16)
            continue;
        h = tower[d_level[v] >> 4];
        idx = d_noise[v] ? 11 : d_hi[v] / 20;
        if (idx >= BARS)
            idx = BARS - 1;
        eq_aim(idx, h);
        eq_aim(idx + 1, h - h / 4);
        eq_aim(idx + 2, h / 2);
        if (idx) {
            eq_aim(idx - 1, h - h / 4);
            if (idx > 1)
                eq_aim(idx - 2, h / 2);
        }
    }
    full = 0;
    for (i = 0; i < BARS; ++i) {
        x = 1 + 3 * i;
        old = eq_h[i];
        nh = eq_to[i];
        if (nh < old)                           /* fall, but not all at once */
            nh = old - nh > 3 ? old - 3 : nh;
        changed = nh != old;
        if (nh > old)
            fill(x, 21 - nh, 2, nh - old, 160, bar_col(i));
        else if (nh < old)
            fill(x, 21 - old, 2, old - nh, 32, 0);
        eq_h[i] = nh;

        c = eq_cap[i];
        nc = c;
        if (nh >= c) {
            nc = nh;
            eq_hold[i] = 12;
        } else if (eq_hold[i]) {
            --eq_hold[i];
        } else {
            nc = c - 1;
            eq_hold[i] = 2;
        }
        if (nc < nh)
            nc = nh;
        if (nc != c && c)                       /* the old cap: bar again, or nothing */
            put2(x, c, c <= nh ? 160 : 32, c <= nh ? bar_col(i) : 0);
        if (nc && (nc != c || changed))
            put2(x, nc, 160, 1);
        eq_cap[i] = nc;
        if (nc >= 18)
            ++full;
    }
    /* the rainbow complete: nearly every bar at the top together. rare, and then
     * not again for a good while */
    if (full >= 11 && !egg && !d_cool && d_mode == 1)
        egg_start((rnd() & 7) == 0 ? 2 : 1);
}

/* ---- the leprechaun, and the unicorn (the rainbow's easter eggs) ---- */

/* one letter, one colour; '.' is whatever is behind */
static uint8_t sp_col(char ch)
{
    switch (ch) {
    case 'g': return 5;     /* coat and hat */
    case 's': return 10;    /* face */
    case 'b': return 8;     /* beard */
    case 'y': return 7;     /* gold */
    case 'p': return 11;    /* the pot */
    case 'W': return 1;     /* unicorn */
    case 'H': return 7;     /* horn */
    case 'M': return 10;    /* mane */
    case 'T': return 4;     /* tail */
    case '1': return 2;     /* the rainbow he leaves behind */
    case '2': return 8;
    case '3': return 7;
    case '4': return 5;
    default:  return 14;
    }
}

/* facing right; the other way round is the same mirrored */
static const char *const sprite[4][5] = {
    { ".g..", "ggg.", "bsb.", "gggy", "g.gp" },
    { ".g..", "ggg.", "bsb.", "gggy", ".g.p" },
    { "111111......H.", "222222....MWW.", "333333TWWWWMW.", "444444.WWWWWW.", "555555.W..WW.." },
    { "111111......H.", "222222....MWW.", "333333TWWWWMW.", "444444.WWWWWW.", "555555..WW..W." }
};

static void egg_draw(void)
{
    static uint8_t r, w;
    static int8_t c;
    static int x;
    static char ch;
    static const char *row;

    w = egg == 1 ? 4 : 14;
    for (r = 0; r < 5; ++r) {
        row = sprite[(egg - 1) * 2 + (egg_t & 1)][r];
        for (c = -2; c < (int8_t)w + 2; ++c) {
            x = egg_x + c;
            if (x < 0 || x > 39)
                continue;
            ch = c < 0 || c >= (int8_t)w ? '.' : row[egg_dir ? c : w - 1 - c];
            if (ch == '.')
                restore(x, egg_y + r);
            else
                cell(x, egg_y + r, 160, sp_col(ch));
        }
    }
}

/* which: 1 the leprechaun, 2 the unicorn */
static void egg_start(uint8_t which)
{
    egg = which;
    egg_t = 0;
    egg_wait = 0;
    egg_dir = rnd() & 1;
    if (which == 1) {                           /* he pops up, stands a moment, runs */
        egg_x = 6 + rnd() % 25;
        egg_y = 15;
        egg_wait = 14;                          /* about half a second */
        dance_border(1);
        d_flash = 4;
    } else {                                    /* the unicorn gallops right across */
        egg_x = egg_dir ? -14 : 40;
        egg_y = 6;
    }
}

static void egg_step(void)
{
    if (!egg)
        return;
    ++egg_t;
    if (egg_wait)
        --egg_wait;
    else if (egg == 2 || (egg_t & 1))               /* the unicorn two cells a call, him one every other */
        egg_x += (egg == 1 ? 1 : 2) * (egg_dir ? 1 : -1);
    egg_draw();
    /* gone when even the margin round it is off the screen */
    if (egg_dir ? egg_x > 41 : egg_x < (egg == 1 ? -5 : -15)) {
        egg = 0;
        d_cool = 7200;                          /* four minutes */
    }
}

/* ---- the SID screen: what the three voices and the filter are doing ---- */

/* the SID's frequency register for each note from C0 up (a PAL clock) */
static const uint16_t note_reg[88] = {
    278, 295, 313, 331, 351, 372, 394, 417, 442, 468, 496, 526, 557, 590, 625, 662,
    702, 743, 788, 834, 884, 937, 992, 1051, 1114, 1180, 1250, 1325, 1403, 1487, 1575,
    1669, 1768, 1873, 1985, 2103, 2228, 2360, 2500, 2649, 2807, 2973, 3150, 3338,
    3536, 3746, 3969, 4205, 4455, 4720, 5001, 5298, 5613, 5947, 6300, 6675, 7072,
    7493, 7938, 8410, 8910, 9440, 10001, 10596, 11226, 11894, 12601, 13350, 14144,
    14985, 15876, 16820, 17820, 18880, 20003, 21192, 22452, 23787, 25202, 26700,
    28288, 29970, 31752, 33640u, 35641u, 37760u, 40005u, 42384u,
};
static const char note_name[24] = "C C#D D#E F F#G G#A A#B ";
static const uint8_t voice_col[3] = { 10, 13, 14 };

static uint16_t sv_freq[3], sv_pw[3], sf_cut;
static uint8_t sv_ctrl[3], sv_ad[3], sv_sr[3], sv_len[3], sf_mode, sf_route, sf_res, d_fresh;

/* text, in the screen's own codes (the capital letters are 1 to 26) */
static void txt(uint8_t x, uint8_t y, const char *s, uint8_t colour)
{
    static uint8_t c;

    for (; *s; ++s, ++x) {
        c = (uint8_t)*s;
        cell(x, y, c >= 'A' && c <= 'Z' ? c - 64 : c, colour);
    }
}

static void hex1(uint8_t x, uint8_t y, uint8_t d, uint8_t colour)
{
    d &= 15;
    cell(x, y, d < 10 ? 48 + d : d - 9, colour);
}

static void hex2(uint8_t x, uint8_t y, uint16_t v, uint8_t digits, uint8_t colour)
{
    static uint8_t i;

    for (i = 0; i < digits; ++i)
        hex1(x + digits - 1 - i, y, (uint8_t)(v >> (4 * i)), colour);
}

/* a label that is lit when its bit is set, dim when not */
static void flag(uint8_t x, uint8_t y, const char *s, uint8_t on, uint8_t colour)
{
    txt(x, y, s, on ? colour : 11);
}

static uint8_t voice_colour(uint8_t v)
{
    return d_colours ? (v == 1 ? 5 : 13) : voice_col[v];
}

static void sid_voice(uint8_t v)
{
    static uint8_t b, c, i, diff, now, ctrl, ad, sr, len, nearest;
    static uint16_t f, pw;
    static const uint8_t *r;

    r = music_frame + voice_at[v];
    b = 1 + 5 * v;
    c = voice_colour(v);
    f = r[0] | ((uint16_t)r[1] << 8);
    ctrl = r[4];
    ad = r[5];
    sr = r[6];
    pw = r[2] | ((uint16_t)(r[3] & 15) << 8);

    if (d_fresh || f != sv_freq[v]) {
        sv_freq[v] = f;
        hex2(28, b, f, 4, 1);
        if (f) {                                /* the nearest note */
            for (i = 0; i < 88 && note_reg[i] < f; ++i)
                ;
            nearest = i;
            if (i == 88)
                nearest = 87;
            else if (i && f - note_reg[i - 1] < note_reg[i] - f)
                nearest = i - 1;
            cell(17, b, note_name[(nearest % 12) * 2] & 63, 1);
            cell(18, b, note_name[(nearest % 12) * 2 + 1] == '#' ? 35 : 32, 1);
            cell(19, b, 48 + nearest / 12, 1);
        } else {
            txt(17, b, "---", 11);
        }
    }
    diff = d_fresh ? 255 : ctrl ^ sv_ctrl[v];
    if (diff & 0xf9) {                          /* waves, gate, sync and ring modulation */
        flag(1, b + 1, "TRI", ctrl & 0x10, c);
        flag(5, b + 1, "SAW", ctrl & 0x20, c);
        flag(9, b + 1, "PUL", ctrl & 0x40, c);
        flag(13, b + 1, "NOI", ctrl & 0x80, c);
        flag(18, b + 1, "GATE", ctrl & 1, c);
        flag(23, b + 1, "RING", ctrl & 4, c);
        flag(28, b + 1, "SYNC", ctrl & 2, c);
    }
    sv_ctrl[v] = ctrl;
    if (d_fresh || ad != sv_ad[v]) {
        sv_ad[v] = ad;
        hex1(2, b + 2, ad >> 4, 1);
        hex1(5, b + 2, ad, 1);
    }
    if (d_fresh || sr != sv_sr[v]) {
        sv_sr[v] = sr;
        hex1(8, b + 2, sr >> 4, 1);
        hex1(11, b + 2, sr, 1);
    }
    if (d_fresh || pw != sv_pw[v]) {
        sv_pw[v] = pw;
        hex2(17, b + 2, pw, 3, 1);
    }
    len = (uint8_t)(((uint16_t)d_level[v] * 38) >> 8);
    now = sv_len[v];
    if (len > now)
        fill(1 + now, b + 3, len - now, 1, 160, c);
    else if (len < now)
        fill(1 + len, b + 3, now - len, 1, 32, 0);
    sv_len[v] = len;
}

static void sid_filter(void)
{
    static uint16_t cut;
    static uint8_t mode, route, res, c;

    cut = (music_frame[21] & 7) | ((uint16_t)music_frame[22] << 3);
    route = music_frame[23] & 15;
    res = music_frame[23] >> 4;
    mode = music_frame[24];
    c = d_colours ? 13 : 7;
    if (d_fresh || (mode ^ sf_mode) & 0xf0 || (route ^ sf_route) & 7) {
        flag(8, 16, "LP", mode & 0x10, c);
        flag(11, 16, "BP", mode & 0x20, c);
        flag(14, 16, "HP", mode & 0x40, c);
        flag(18, 16, "V1", route & 1, c);
        flag(21, 16, "V2", route & 2, c);
        flag(24, 16, "V3", route & 4, c);
        flag(28, 16, "3OFF", mode & 0x80, c);
    }
    if (d_fresh || cut != sf_cut) {
        sf_cut = cut;
        hex2(5, 17, cut, 3, 1);
    }
    if (d_fresh || res != sf_res) {
        sf_res = res;
        hex1(14, 17, res, 1);
    }
    if (d_fresh || (mode ^ sf_mode) & 15)
        hex1(22, 17, mode, 1);
    sf_mode = mode;
    sf_route = route;
}

static void sid_enter(void)
{
    static uint8_t v, b, c;

    c = d_colours ? 5 : 15;
    txt(1, 0, "SID 1 OF 1  3 VOICES  VALUES IN HEX", c);
    for (v = 0; v < 3; ++v) {
        b = 1 + 5 * v;
        txt(1, b, "VOICE", voice_colour(v));
        cell(7, b, 49 + v, voice_colour(v));
        txt(12, b, "NOTE", c);
        txt(23, b, "FREQ", c);
        txt(1, b + 2, "A", c);
        txt(4, b + 2, "D", c);
        txt(7, b + 2, "S", c);
        txt(10, b + 2, "R", c);
        txt(14, b + 2, "PW", c);
        sv_len[v] = 0;
    }
    txt(1, 16, "FILTER", c);
    txt(1, 17, "CUT", c);
    txt(10, 17, "RES", c);
    txt(18, 17, "VOL", c);
    d_fresh = 1;
}

static void sid_step(void)
{
    static uint8_t v;

    for (v = 0; v < 3; ++v)
        sid_voice(v);
    sid_filter();
    d_fresh = 0;
}

/* ---- aquarium ---- */

static const uint8_t pat3[2][3] = { { 60, 62, 60 }, { 62, 60, 62 } };          /* left, right */
static const uint8_t pat5[2][5] = { { 60, 62, 160, 160, 60 }, { 62, 60, 160, 160, 62 } };

static void fish_draw(uint8_t i, uint8_t erase)
{
    static uint8_t k, n, colour;
    static const uint8_t *pat;

    n = fs_len[i];
    pat = n == 3 ? pat3[fs_dir[i]] : pat5[fs_dir[i]];
    colour = fish_colour[i];
    for (k = 0; k < n; ++k)
        if (erase)
            cell(fs_x[i] + k, fs_y[i], 32, 0);
        else
            cell(fs_x[i] + k, fs_y[i], pat[k], colour);
}

static void fish_move(uint8_t i)
{
    static uint8_t turn;

    turn = fs_dir[i] ? fs_x[i] + fs_len[i] >= 40 : fs_x[i] == 0;
    if (rnd() < 20) {                           /* drift up or down: all of it moves */
        fish_draw(i, 1);
        if (rnd() & 1) {
            if (fs_y[i] < 13)
                ++fs_y[i];
        } else if (fs_y[i] > 1) {
            --fs_y[i];
        }
    } else if (!turn) {                         /* sideways: only the trailing cell goes */
        cell(fs_dir[i] ? fs_x[i] : fs_x[i] + fs_len[i] - 1, fs_y[i], 32, 0);
    }
    if (turn)
        fs_dir[i] = !fs_dir[i];
    else
        fs_x[i] += fs_dir[i] ? 1 : -1;
    fish_draw(i, 0);
}

static void bubble(uint8_t x)
{
    static uint8_t i;

    for (i = 0; i < BUBS; ++i)
        if (!bb_y[i]) {
            bb_x[i] = x;
            bb_y[i] = 16;
            return;
        }
}

/* what lies on the sand: a treasure chest with coins, or a wrecked ship, by turns */
static uint8_t wreck, chest, spark;
static const uint8_t coin_x[3] = { 13, 15, 16 };

static void sunken(void)
{
    chest = !(wreck++ & 1);
    spark = 0;
    if (chest) {
        fill(12, 17, 6, 1, 160, 8);             /* lid */
        fill(12, 18, 6, 2, 160, 9);             /* body */
        fill(14, 18, 2, 1, 160, 7);             /* the lock */
        cell(13, 16, 81, 7);                    /* coins spilling out */
        cell(15, 16, 81, 7);
        cell(16, 16, 81, 7);
    } else {
        fill(28, 18, 7, 1, 160, 9);             /* hull */
        fill(29, 19, 5, 1, 160, 8);
        fill(31, 14, 1, 4, 93, 11);             /* mast */
        fill(32, 14, 2, 3, 160, 1);             /* torn sail */
        cell(33, 16, 32, 0);
        cell(30, 17, 160, 1);
    }
}

static void tank_enter(void)
{
    static uint8_t i, h;

    fill(0, 20, 40, 1, 160, 8);                 /* sand */
    for (i = 0; i < WEED; ++i)
        for (h = 0; h < 3 + (i & 1); ++h)
            cell(weed_at[i], 19 - h, 160, 5);
    sunken();
    for (i = 0; i < FISH; ++i) {
        fs_len[i] = i & 1 ? 5 : 3;
        fs_dir[i] = (i >> 1) & 1;
        fs_x[i] = 4 + i * 5;
        fs_y[i] = 2 + i * 2;
        fs_wait[i] = 7 + 2 * (i & 1);               /* a cell every 7 to 9 steps */
        fs_cnt[i] = 0;
        fish_draw(i, 0);
    }
    for (i = 0; i < BUBS; ++i)
        bb_y[i] = 0;
}

static void tank_step(uint8_t note, uint8_t loud)
{
    static uint8_t v, i, w, x, rise;

    if (d_dart)
        --d_dart;
    for (v = 0; v < 3; ++v)
        if (note & voice_bit[v]) {
            if (!d_dart) {                      /* a dart, but not on every note */
                fish_move(v);
                fish_move(v);
                fish_move(v + 3);
                d_dart = 12;
            }
            x = (uint8_t)(((uint16_t)d_hi[v] * 5) >> 5);
            bubble(x > 39 ? 39 : x);
        }
    for (i = 0; i < FISH; ++i) {
        w = fs_wait[i] - (loud >> 6 > 2 ? 2 : loud >> 6);   /* a little quicker when loud */
        if (++fs_cnt[i] >= w) {
            fs_cnt[i] = 0;
            fish_move(i);
        }
    }
    if (chest) {                                /* a coin glints now and then */
        if (spark) {
            cell(coin_x[spark - 1], 16, 81, 7);
            spark = 0;
        } else if (!(rnd() & 15)) {
            spark = 1 + rnd() % 3;
            cell(coin_x[spark - 1], 16, 81, 1);
        }
    }
    rise = (rise + 1) & 3;                      /* bubbles rise every fourth step */
    for (i = 0; i < BUBS && !rise; ++i)
        if (bb_y[i]) {
            cell(bb_x[i], bb_y[i], 32, 0);
            if (--bb_y[i]) {
                if (!(rnd() & 3) && bb_x[i] < 39)
                    ++bb_x[i];
                cell(bb_x[i], bb_y[i], 87, 3);
            }
        }
}

/* ---- the whole screen ---- */

/* 0: the face (to talk with), 1 to 3: a scene */
static void dance_mode(uint8_t m)
{
    static uint8_t i;

    if (m == d_mode)
        return;
    d_mode = m;
    d_idle = 0;
    egg = 0;
    CLEAR(0, 0, 40, 21);
    if (!m) {
        draw_face();
        return;
    }
    d_scene = m;
    for (i = 0; i < BARS; ++i)
        eq_h[i] = eq_cap[i] = eq_hold[i] = 0;
    if (m == 2)
        sid_enter();
    if (m == 3)
        tank_enter();
}

static void dance_begin(uint8_t colours)
{
    static uint8_t i;

    d_colours = colours;
    d_level[0] = d_level[1] = d_level[2] = 0;
    d_gate[0] = d_gate[1] = d_gate[2] = 0;
    d_flash = d_beat = d_frame = 0;
    d_cool = 600;                                   /* the first twenty seconds are quiet */
    for (i = 0; i < 40; ++i)
        bar_at[i] = 255;
    for (i = 0; i < BARS; ++i)
        bar_at[1 + 3 * i] = bar_at[2 + 3 * i] = i;
    d_mode = 255;
    dance_mode(d_scene);
}

static void dance_end(void)
{
    CLEAR(0, 0, 40, 21);
    d_mode = 0;
    dance_shake(0);
    dance_border_rest();
}

/* the l and u keys: let one of them out now (to see them), whatever the odds */
static void dance_egg(uint8_t which)
{
    dance_mode(1);
    if (!egg)
        egg_start(which);
}

/* the v key: the next scene, or back to the scene from the face */
static void dance_next(void)
{
    dance_mode(d_mode ? d_mode % 3 + 1 : d_scene);
}

/* once an interrupt's worth of time: read the registers and move things */
static void dance_step(void)
{
    static uint8_t v, hit, note, loudest, ctrl, gate, hi, target, lv;
    static const uint8_t *r;

    ++d_frame;
    if (d_cool)
        --d_cool;
    hit = note = loudest = 0;
    for (v = 0; v < 3; ++v) {
        r = music_frame + voice_at[v];
        ctrl = r[4];
        gate = ctrl & 1;
        hi = r[1];
        lv = d_level[v];
        d_noise[v] = ctrl & 0x80;
        if (gate) {
            if (!d_gate[v]) {                       /* a note starts */
                lv = 255;
                note |= voice_bit[v];
                if (d_noise[v] || hi < 0x10)        /* drums, or something low */
                    hit = 1;
            } else if (hi != d_hi[v] && lv < 200) {
                lv = 200;                           /* an arpeggio step */
            }
            target = r[6] & 0xf0;                   /* it falls towards the sustain */
            if (lv > target)
                lv -= ((lv - target) >> 2) + 1;
        } else if (lv) {
            lv -= (lv >> 2) + 1;                    /* and away when the key is up */
        }
        d_gate[v] = gate;
        d_hi[v] = hi;
        d_level[v] = lv;
        if (lv > loudest)
            loudest = lv;
    }

    if (hit) {
        ++d_beat;
        d_flash = 2;
        dance_border(beat_colour[d_colours][d_beat % 3]);
    }
    if (d_flash && !--d_flash)
        dance_border_rest();

    if (!d_mode) {                                  /* the face, while he talks: then back */
        if (talking || listening || waiting)
            d_idle = 0;
        else if (d_idle < 120 && ++d_idle == 120)
            dance_mode(d_scene);
    } else if (d_mode == 1) {
        eq_step();
        egg_step();                                 /* after the bars: it draws over them */
    } else if (d_mode == 2) {
        sid_step();
    } else {
        tank_step(note, loudest);
    }
}
