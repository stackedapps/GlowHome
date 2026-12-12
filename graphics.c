#include "graphics.h"
#include <libndls.h>
#include <stdlib.h>
#include <string.h>

static uint16_t *g_backbuffer = NULL;

/* Precomputed 256-entry Q12 Sine LUT (4096 = 1.0, fits cleanly in L1 cache) */
static const int16_t SIN_LUT[256] = {
        0,   101,   201,   301,   401,   501,   601,   700,
      799,   897,   995,  1092,  1189,  1285,  1380,  1474,
     1567,  1660,  1751,  1842,  1931,  2019,  2106,  2191,
     2276,  2359,  2440,  2520,  2598,  2675,  2751,  2824,
     2896,  2967,  3035,  3102,  3166,  3229,  3290,  3349,
     3406,  3461,  3513,  3564,  3612,  3659,  3703,  3745,
     3784,  3822,  3857,  3889,  3920,  3948,  3973,  3996,
     4017,  4035,  4050,  4063,  4073,  4081,  4086,  4089,
     4096,  4089,  4086,  4081,  4073,  4063,  4050,  4035,
     4017,  3996,  3973,  3948,  3920,  3889,  3857,  3822,
     3784,  3745,  3703,  3659,  3612,  3564,  3513,  3461,
     3406,  3349,  3290,  3229,  3166,  3102,  3035,  2967,
     2896,  2824,  2751,  2675,  2598,  2520,  2440,  2359,
     2276,  2191,  2106,  2019,  1931,  1842,  1751,  1660,
     1567,  1474,  1380,  1285,  1189,  1092,   995,   897,
      799,   700,   601,   501,   401,   301,   201,   101,
        0,  -101,  -201,  -301,  -401,  -501,  -601,  -700,
     -799,  -897,  -995, -1092, -1189, -1285, -1380, -1474,
    -1567, -1660, -1751, -1842, -1931, -2019, -2106, -2191,
    -2276, -2359, -2440, -2520, -2598, -2675, -2751, -2824,
    -2896, -2967, -3035, -3102, -3166, -3229, -3290, -3349,
    -3406, -3461, -3513, -3564, -3612, -3659, -3703, -3745,
    -3784, -3822, -3857, -3889, -3920, -3948, -3973, -3996,
    -4017, -4035, -4050, -4063, -4073, -4081, -4086, -4089,
    -4096, -4089, -4086, -4081, -4073, -4063, -4050, -4035,
    -4017, -3996, -3973, -3948, -3920, -3889, -3857, -3822,
    -3784, -3745, -3703, -3659, -3612, -3564, -3513, -3461,
    -3406, -3349, -3290, -3229, -3166, -3102, -3035, -2967,
    -2896, -2824, -2751, -2675, -2598, -2520, -2440, -2359,
    -2276, -2191, -2106, -2019, -1931, -1842, -1751, -1660,
    -1567, -1474, -1380, -1285, -1189, -1092,  -995,  -897,
     -799,  -700,  -601,  -501,  -401,  -301,  -201,  -101
};

/* Crisp 8x8 ASCII Bitmap Font (ASCII 32..126) */
static const uint8_t FONT8X8[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* 32 ' ' */
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* 33 '!' */
    {0x36,0x36,0x14,0x00,0x00,0x00,0x00,0x00}, /* 34 '"' */
    {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, /* 35 '#' */
    {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, /* 36 '$' */
    {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00}, /* 37 '%' */
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, /* 38 '&' */
    {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, /* 39 ''' */
    {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, /* 40 '(' */
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, /* 41 ')' */
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* 42 '*' */
    {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, /* 43 '+' */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, /* 44 ',' */
    {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, /* 45 '-' */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, /* 46 '.' */
    {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, /* 47 '/' */
    {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, /* 48 '0' */
    {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, /* 49 '1' */
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, /* 50 '2' */
    {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, /* 51 '3' */
    {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, /* 52 '4' */
    {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, /* 53 '5' */
    {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, /* 54 '6' */
    {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, /* 55 '7' */
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, /* 56 '8' */
    {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, /* 57 '9' */
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, /* 58 ':' */
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, /* 59 ';' */
    {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, /* 60 '<' */
    {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00}, /* 61 '=' */
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, /* 62 '>' */
    {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, /* 63 '?' */
    {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, /* 64 '@' */
    {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, /* 65 'A' */
    {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, /* 66 'B' */
    {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, /* 67 'C' */
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, /* 68 'D' */
    {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, /* 69 'E' */
    {0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00}, /* 70 'F' */
    {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, /* 71 'G' */
    {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, /* 72 'H' */
    {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* 73 'I' */
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, /* 74 'J' */
    {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, /* 75 'K' */
    {0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00}, /* 76 'L' */
    {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, /* 77 'M' */
    {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, /* 78 'N' */
    {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00}, /* 79 'O' */
    {0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, /* 80 'P' */
    {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, /* 81 'Q' */
    {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, /* 82 'R' */
    {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, /* 83 'S' */
    {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* 84 'T' */
    {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, /* 85 'U' */
    {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* 86 'V' */
    {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, /* 87 'W' */
    {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, /* 88 'X' */
    {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, /* 89 'Y' */
    {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, /* 90 'Z' */
    {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00}, /* 91 '[' */
    {0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, /* 92 '\' */
    {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, /* 93 ']' */
    {0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00}, /* 94 '^' */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, /* 95 '_' */
    {0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00}, /* 96 '`' */
    {0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00}, /* 97 'a' */
    {0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00}, /* 98 'b' */
    {0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00}, /* 99 'c' */
    {0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0x00}, /* 100 'd' */
    {0x00,0x00,0x1E,0x33,0x3F,0x03,0x1E,0x00}, /* 101 'e' */
    {0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0x00}, /* 102 'f' */
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F}, /* 103 'g' */
    {0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00}, /* 104 'h' */
    {0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00}, /* 105 'i' */
    {0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E}, /* 106 'j' */
    {0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00}, /* 107 'k' */
    {0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* 108 'l' */
    {0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00}, /* 109 'm' */
    {0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00}, /* 110 'n' */
    {0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00}, /* 111 'o' */
    {0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F}, /* 112 'p' */
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78}, /* 113 'q' */
    {0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00}, /* 114 'r' */
    {0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00}, /* 115 's' */
    {0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00}, /* 116 't' */
    {0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00}, /* 117 'u' */
    {0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* 118 'v' */
    {0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00}, /* 119 'w' */
    {0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00}, /* 120 'x' */
    {0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F}, /* 121 'y' */
    {0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00}, /* 122 'z' */
    {0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00}, /* 123 '{' */
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00}, /* 124 '|' */
    {0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00}, /* 125 '}' */
    {0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00}  /* 126 '~' */
};

int32_t gfx_sin(uint8_t angle) {
    return (int32_t)SIN_LUT[angle];
}

int32_t gfx_cos(uint8_t angle) {
    return (int32_t)SIN_LUT[(uint8_t)(angle + 64)];
}

bool gfx_init(void) {
    if (!g_backbuffer) {
        g_backbuffer = (uint16_t *)malloc(SCREEN_PIXELS * sizeof(uint16_t));
        if (!g_backbuffer) return false;
    }
    memset(g_backbuffer, 0, SCREEN_PIXELS * sizeof(uint16_t));
    if (!lcd_init(SCR_320x240_565)) {
        free(g_backbuffer);
        g_backbuffer = NULL;
        return false;
    }
    return true;
}

void gfx_shutdown(void) {
    lcd_init(SCR_TYPE_INVALID);
    if (g_backbuffer) {
        free(g_backbuffer);
        g_backbuffer = NULL;
    }
}

uint16_t* gfx_get_backbuffer(void) {
    return g_backbuffer;
}

void gfx_present(void) {
    if (g_backbuffer) {
        lcd_blit(g_backbuffer, SCR_320x240_565);
    }
}

/* Fast 5-bit/6-bit RGB565 alpha blend (alpha: 0..255) */
uint16_t gfx_blend_alpha(uint16_t dst, uint16_t src, uint8_t alpha) {
    if (alpha == 0) return dst;
    if (alpha == 255) return src;
    uint32_t a = (uint32_t)(alpha >> 3); /* 0..31 */
    uint32_t inv = 31 - a;

    uint32_t sr = (src >> 11) & 0x1F;
    uint32_t sg = (src >> 5)  & 0x3F;
    uint32_t sb =  src        & 0x1F;

    uint32_t dr = (dst >> 11) & 0x1F;
    uint32_t dg = (dst >> 5)  & 0x3F;
    uint32_t db =  dst        & 0x1F;

    uint32_t r = (sr * a + dr * inv) >> 5;
    uint32_t g = (sg * a + dg * inv) >> 5;
    uint32_t b = (sb * a + db * inv) >> 5;

    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* Saturated RGB565 additive glow blend */
uint16_t gfx_blend_add(uint16_t dst, uint16_t src) {
    uint32_t r = ((dst >> 11) & 0x1F) + ((src >> 11) & 0x1F);
    uint32_t g = ((dst >> 5)  & 0x3F) + ((src >> 5)  & 0x3F);
    uint32_t b = ( dst        & 0x1F) + ( src        & 0x1F);

    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (b > 31) b = 31;

    return (uint16_t)((r << 11) | (g << 5) | b);
}

uint16_t gfx_lerp_color(uint16_t c1, uint16_t c2, uint8_t t) {
    return gfx_blend_alpha(c1, c2, t);
}

/* 32-bit word-aligned fast screen clear */
void gfx_clear(uint16_t color) {
    uint32_t *dst = (uint32_t *)g_backbuffer;
    uint32_t pair = ((uint32_t)color << 16) | color;
    int count = SCREEN_PIXELS >> 1;
    while (count >= 8) {
        dst[0] = pair; dst[1] = pair; dst[2] = pair; dst[3] = pair;
        dst[4] = pair; dst[5] = pair; dst[6] = pair; dst[7] = pair;
        dst += 8;
        count -= 8;
    }
    while (count-- > 0) {
        *dst++ = pair;
    }
}

void gfx_clear_gradient(uint16_t top_col, uint16_t bot_col) {
    for (int y = 0; y < SCREEN_H; ++y) {
        uint8_t t = (uint8_t)((y * 255) / (SCREEN_H - 1));
        uint16_t row_col = gfx_lerp_color(top_col, bot_col, t);
        uint32_t pair = ((uint32_t)row_col << 16) | row_col;
        uint32_t *row = (uint32_t *)(g_backbuffer + y * SCREEN_W);
        for (int i = 0; i < (SCREEN_W >> 1); ++i) {
            row[i] = pair;
        }
    }
}

void gfx_put_pixel(int x, int y, uint16_t color) {
    if ((unsigned)x < SCREEN_W && (unsigned)y < SCREEN_H) {
        g_backbuffer[y * SCREEN_W + x] = color;
    }
}

void gfx_put_pixel_alpha(int x, int y, uint16_t color, uint8_t alpha) {
    if ((unsigned)x < SCREEN_W && (unsigned)y < SCREEN_H) {
        uint16_t *p = &g_backbuffer[y * SCREEN_W + x];
        *p = gfx_blend_alpha(*p, color, alpha);
    }
}

void gfx_put_pixel_add(int x, int y, uint16_t color) {
    if ((unsigned)x < SCREEN_W && (unsigned)y < SCREEN_H) {
        uint16_t *p = &g_backbuffer[y * SCREEN_W + x];
        *p = gfx_blend_add(*p, color);
    }
}

void gfx_hline(int x1, int x2, int y, uint16_t color) {
    if ((unsigned)y >= SCREEN_H) return;
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    if (x2 < 0 || x1 >= SCREEN_W) return;
    if (x1 < 0) x1 = 0;
    if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
    uint16_t *p = g_backbuffer + y * SCREEN_W + x1;
    for (int x = x1; x <= x2; ++x) *p++ = color;
}

void gfx_hline_alpha(int x1, int x2, int y, uint16_t color, uint8_t alpha) {
    if ((unsigned)y >= SCREEN_H) return;
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    if (x2 < 0 || x1 >= SCREEN_W) return;
    if (x1 < 0) x1 = 0;
    if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
    uint16_t *p = g_backbuffer + y * SCREEN_W + x1;
    for (int x = x1; x <= x2; ++x, ++p) *p = gfx_blend_alpha(*p, color, alpha);
}

void gfx_hline_add(int x1, int x2, int y, uint16_t color) {
    if ((unsigned)y >= SCREEN_H) return;
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    if (x2 < 0 || x1 >= SCREEN_W) return;
    if (x1 < 0) x1 = 0;
    if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
    uint16_t *p = g_backbuffer + y * SCREEN_W + x1;
    for (int x = x1; x <= x2; ++x, ++p) *p = gfx_blend_add(*p, color);
}

void gfx_vline(int x, int y1, int y2, uint16_t color) {
    if ((unsigned)x >= SCREEN_W) return;
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; }
    if (y2 < 0 || y1 >= SCREEN_H) return;
    if (y1 < 0) y1 = 0;
    if (y2 >= SCREEN_H) y2 = SCREEN_H - 1;
    uint16_t *p = g_backbuffer + y1 * SCREEN_W + x;
    for (int y = y1; y <= y2; ++y, p += SCREEN_W) *p = color;
}

void gfx_vline_alpha(int x, int y1, int y2, uint16_t color, uint8_t alpha) {
    if ((unsigned)x >= SCREEN_W) return;
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; }
    if (y2 < 0 || y1 >= SCREEN_H) return;
    if (y1 < 0) y1 = 0;
    if (y2 >= SCREEN_H) y2 = SCREEN_H - 1;
    uint16_t *p = g_backbuffer + y1 * SCREEN_W + x;
    for (int y = y1; y <= y2; ++y, p += SCREEN_W) *p = gfx_blend_alpha(*p, color, alpha);
}

void gfx_draw_line(int x0, int y0, int x1, int y1, uint16_t color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        gfx_put_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_draw_line_add(int x0, int y0, int x1, int y1, uint16_t color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        gfx_put_pixel_add(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_draw_rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    gfx_hline(x, x + w - 1, y, color);
    gfx_hline(x, x + w - 1, y + h - 1, color);
    gfx_vline(x, y, y + h - 1, color);
    gfx_vline(x + w - 1, y, y + h - 1, color);
}

void gfx_fill_rect(int x, int y, int w, int h, uint16_t color) {
    for (int row = y; row < y + h; ++row) {
        gfx_hline(x, x + w - 1, row, color);
    }
}

void gfx_fill_rect_alpha(int x, int y, int w, int h, uint16_t color, uint8_t alpha) {
    for (int row = y; row < y + h; ++row) {
        gfx_hline_alpha(x, x + w - 1, row, color, alpha);
    }
}

/* Scanline alpha-blended triangle rasterizer for faceted crystal shards */
void gfx_fill_triangle_alpha(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color, uint8_t alpha) {
    if (y0 > y1) { int tx = x0, ty = y0; x0 = x1; y0 = y1; x1 = tx; y1 = ty; }
    if (y0 > y2) { int tx = x0, ty = y0; x0 = x2; y0 = y2; x2 = tx; y2 = ty; }
    if (y1 > y2) { int tx = x1, ty = y1; x1 = x2; y1 = y2; x2 = tx; y2 = ty; }

    int total_h = y2 - y0;
    if (total_h == 0) return;

    for (int i = 0; i <= total_h; ++i) {
        bool second_half = (i > y1 - y0) || (y1 == y0);
        int seg_h = second_half ? (y2 - y1) : (y1 - y0);
        if (seg_h == 0) continue;

        int ax = x0 + ((x2 - x0) * i) / total_h;
        int bx = second_half
                 ? (x1 + ((x2 - x1) * (i - (y1 - y0))) / seg_h)
                 : (x0 + ((x1 - x0) * i) / seg_h);

        gfx_hline_alpha(ax, bx, y0 + i, color, alpha);
    }
}

void gfx_draw_circle_add(int cx, int cy, int r, uint16_t color) {
    if (r <= 0) return;
    int x = r, y = 0;
    int err = 1 - x;
    while (x >= y) {
        gfx_put_pixel_add(cx + x, cy + y, color);
        gfx_put_pixel_add(cx + y, cy + x, color);
        gfx_put_pixel_add(cx - y, cy + x, color);
        gfx_put_pixel_add(cx - x, cy + y, color);
        gfx_put_pixel_add(cx - x, cy - y, color);
        gfx_put_pixel_add(cx - y, cy - x, color);
        gfx_put_pixel_add(cx + y, cy - x, color);
        gfx_put_pixel_add(cx + x, cy - y, color);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

/* Beveled octagonal crystal container with optional outer glow halo */
void gfx_draw_crystal_panel(int x, int y, int w, int h, int bevel,
                            uint16_t fill_col, uint8_t fill_alpha,
                            uint16_t border_col, uint16_t glow_col, bool selected) {
    int x2 = x + w - 1;
    int y2 = y + h - 1;

    /* Outer glow aura when active/selected */
    if (selected) {
        for (int g = 1; g <= 3; ++g) {
            uint16_t halo = (g == 1) ? glow_col : gfx_lerp_color(glow_col, COL_OBSIDIAN, (uint8_t)(g * 75));
            int gx1 = x - g, gy1 = y - g, gx2 = x2 + g, gy2 = y2 + g;
            int gb = bevel + g;
            gfx_hline_add(gx1 + gb, gx2 - gb, gy1, halo);
            gfx_hline_add(gx1 + gb, gx2 - gb, gy2, halo);
            gfx_vline(gx1, gy1 + gb, gy2 - gb, gfx_blend_add(COL_OBSIDIAN, halo));
            gfx_vline(gx2, gy1 + gb, gy2 - gb, gfx_blend_add(COL_OBSIDIAN, halo));
            gfx_draw_line_add(gx1, gy1 + gb, gx1 + gb, gy1, halo);
            gfx_draw_line_add(gx2 - gb, gy1, gx2, gy1 + gb, halo);
            gfx_draw_line_add(gx1, gy2 - gb, gx1 + gb, gy2, halo);
            gfx_draw_line_add(gx2 - gb, gy2, gx2, gy2 - gb, halo);
        }
    }

    /* Translucent beveled crystal interior */
    for (int row = 0; row < h; ++row) {
        int inset = 0;
        if (row < bevel) inset = bevel - row;
        else if (row >= h - bevel) inset = row - (h - bevel - 1);
        gfx_hline_alpha(x + inset, x2 - inset, y + row, fill_col, fill_alpha);
    }

    /* Top specular crystal sheen */
    gfx_hline_add(x + bevel + 1, x2 - bevel - 1, y + 1, gfx_lerp_color(border_col, COL_OBSIDIAN, 130));

    /* Crisp beveled crystal perimeter */
    gfx_hline(x + bevel, x2 - bevel, y, border_col);
    gfx_hline(x + bevel, x2 - bevel, y2, border_col);
    gfx_vline(x, y + bevel, y2 - bevel, border_col);
    gfx_vline(x2, y + bevel, y2 - bevel, border_col);

    gfx_draw_line(x, y + bevel, x + bevel, y, border_col);
    gfx_draw_line(x2 - bevel, y, x2, y + bevel, border_col);
    gfx_draw_line(x, y2 - bevel, x + bevel, y2, border_col);
    gfx_draw_line(x2 - bevel, y2, x2, y2 - bevel, border_col);
}

/* Rotating 3D-projected faceted amethyst crystal shard */
void gfx_draw_crystal_shard(int cx, int cy, int radius, uint8_t angle,
                            uint16_t dark_facet, uint16_t light_facet, uint16_t edge_col) {
    int32_t s = gfx_sin(angle);
    int32_t c = gfx_cos(angle);

    /* Top & bottom elongated apexes */
    int top_x = cx + (int)((s * (radius >> 2)) >> FP_SHIFT);
    int top_y = cy - (int)((c * radius) >> FP_SHIFT);
    int bot_x = cx - (int)((s * (radius >> 2)) >> FP_SHIFT);
    int bot_y = cy + (int)((c * radius) >> FP_SHIFT);

    /* Equatorial waist vertices (foreshortened for 3D spin illusion) */
    int eq_w = (radius * 5) >> 3;
    int left_x  = cx - (int)((c * eq_w) >> FP_SHIFT);
    int left_y  = cy - (int)((s * (eq_w >> 2)) >> FP_SHIFT);
    int right_x = cx + (int)((c * eq_w) >> FP_SHIFT);
    int right_y = cy + (int)((s * (eq_w >> 2)) >> FP_SHIFT);

    int mid_x = cx + (int)((gfx_sin((uint8_t)(angle + 48)) * (eq_w >> 1)) >> FP_SHIFT);
    int mid_y = cy + (int)((gfx_cos((uint8_t)(angle + 48)) * (eq_w >> 2)) >> FP_SHIFT);

    /* Shaded crystal facets */
    gfx_fill_triangle_alpha(top_x, top_y, left_x, left_y, mid_x, mid_y, light_facet, 85);
    gfx_fill_triangle_alpha(top_x, top_y, mid_x, mid_y, right_x, right_y, dark_facet, 95);
    gfx_fill_triangle_alpha(bot_x, bot_y, left_x, left_y, mid_x, mid_y, dark_facet, 95);
    gfx_fill_triangle_alpha(bot_x, bot_y, mid_x, mid_y, right_x, right_y, light_facet, 70);

    /* Glowing wireframe facet ridges */
    gfx_draw_line_add(top_x, top_y, left_x, left_y, edge_col);
    gfx_draw_line_add(top_x, top_y, right_x, right_y, edge_col);
    gfx_draw_line_add(top_x, top_y, mid_x, mid_y, edge_col);
    gfx_draw_line_add(bot_x, bot_y, left_x, left_y, edge_col);
    gfx_draw_line_add(bot_x, bot_y, right_x, right_y, edge_col);
    gfx_draw_line_add(bot_x, bot_y, mid_x, mid_y, edge_col);
    gfx_draw_line_add(left_x, left_y, mid_x, mid_y, edge_col);
    gfx_draw_line_add(mid_x, mid_y, right_x, right_y, edge_col);
}

void gfx_draw_char(int x, int y, char c, uint16_t color, int scale) {
    if (c < 32 || c > 126) c = '?';
    const uint8_t *glyph = FONT8X8[(int)c - 32];
    for (int row = 0; row < 8; ++row) {
        uint8_t bits = glyph[row];
        if (!bits) continue;
        for (int col = 0; col < 8; ++col) {
            if (bits & (1 << col)) {
                if (scale <= 1) {
                    gfx_put_pixel(x + col, y + row, color);
                } else {
                    gfx_fill_rect(x + col * scale, y + row * scale, scale, scale, color);
                }
            }
        }
    }
}

void gfx_draw_text(int x, int y, const char *str, uint16_t color, int scale) {
    if (!str) return;
    int adv = 8 * scale;
    while (*str) {
        gfx_draw_char(x, y, *str++, color, scale);
        x += adv;
    }
}

void gfx_draw_text_shadow(int x, int y, const char *str, uint16_t color, uint16_t shadow, int scale) {
    gfx_draw_text(x + 1, y + 1, str, shadow, scale);
    gfx_draw_text(x, y, str, color, scale);
}

void gfx_draw_text_centered(int cx, int y, const char *str, uint16_t color, int scale) {
    if (!str) return;
    int len = (int)strlen(str);
    int w = len * 8 * scale;
    gfx_draw_text(cx - (w >> 1), y, str, color, scale);
}
