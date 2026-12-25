#include "gfx_1bit.h"
#include <string.h>

/* Compact 5x7 ASCII font (0x20..0x5F) — original bitmaps, 5 bytes per glyph (column-major) */
static const uint8_t s_font5x7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' ' 32
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
};

void kuro_fb_clear(kuro_fb_t *fb, uint8_t color) {
    memset(fb->buf, color ? 0xFF : 0x00, KURO_FB_BYTES);
}

void kuro_fb_set_pixel(kuro_fb_t *fb, int x, int y, uint8_t color) {
    if (x < 0 || x >= KURO_FB_WIDTH || y < 0 || y >= KURO_FB_HEIGHT) return;
    int idx = y * KURO_FB_STRIDE + (x >> 3);
    uint8_t mask = (uint8_t)(0x80U >> (x & 7));
    if (color) fb->buf[idx] |= mask;
    else fb->buf[idx] &= (uint8_t)(~mask);
}

uint8_t kuro_fb_get_pixel(const kuro_fb_t *fb, int x, int y) {
    if (x < 0 || x >= KURO_FB_WIDTH || y < 0 || y >= KURO_FB_HEIGHT) return KURO_COLOR_WHITE;
    int idx = y * KURO_FB_STRIDE + (x >> 3);
    return (fb->buf[idx] & (0x80U >> (x & 7))) ? KURO_COLOR_WHITE : KURO_COLOR_BLACK;
}

void kuro_fb_draw_hline(kuro_fb_t *fb, int x, int y, int w, uint8_t color) {
    for (int i = 0; i < w; ++i) kuro_fb_set_pixel(fb, x + i, y, color);
}

void kuro_fb_draw_vline(kuro_fb_t *fb, int x, int y, int h, uint8_t color) {
    for (int i = 0; i < h; ++i) kuro_fb_set_pixel(fb, x, y + i, color);
}

void kuro_fb_draw_rect(kuro_fb_t *fb, int x, int y, int w, int h, uint8_t color) {
    kuro_fb_draw_hline(fb, x, y, w, color);
    kuro_fb_draw_hline(fb, x, y + h - 1, w, color);
    kuro_fb_draw_vline(fb, x, y, h, color);
    kuro_fb_draw_vline(fb, x + w - 1, y, h, color);
}

void kuro_fb_fill_rect(kuro_fb_t *fb, int x, int y, int w, int h, uint8_t color) {
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            kuro_fb_set_pixel(fb, x + i, y + j, color);
}

void kuro_fb_fill_circle(kuro_fb_t *fb, int cx, int cy, int r, uint8_t color) {
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx)
            if (dx * dx + dy * dy <= r * r)
                kuro_fb_set_pixel(fb, cx + dx, cy + dy, color);
}

void kuro_fb_draw_circle(kuro_fb_t *fb, int cx, int cy, int r, uint8_t color) {
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= r * r && d2 >= (r - 1) * (r - 1))
                kuro_fb_set_pixel(fb, cx + dx, cy + dy, color);
        }
    }
}

void kuro_fb_blit_1bit(kuro_fb_t *fb, int dst_x, int dst_y,
                       const uint8_t *src, int src_w, int src_h, int src_stride) {
    for (int y = 0; y < src_h; ++y) {
        for (int x = 0; x < src_w; ++x) {
            uint8_t b = src[y * src_stride + (x >> 3)];
            uint8_t px = (b & (0x80U >> (x & 7))) ? KURO_COLOR_WHITE : KURO_COLOR_BLACK;
            kuro_fb_set_pixel(fb, dst_x + x, dst_y + y, px);
        }
    }
}

static char to_upper_ascii(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    return c;
}

int kuro_fb_text_width(const char *s, int scale) {
    if (!s || !*s) return 0;
    int len = (int)strlen(s);
    return len * (6 * scale) - scale;
}

void kuro_fb_draw_text(kuro_fb_t *fb, int x, int y, const char *s, int scale, uint8_t color) {
    int cx = x;
    while (*s) {
        char ch = to_upper_ascii(*s++);
        if (ch == '~') ch = '-';
        if (ch < 0x20 || ch > 0x5F) ch = ' ';
        const uint8_t *g = s_font5x7[ch - 0x20];
        for (int col = 0; col < 5; ++col) {
            uint8_t bits = g[col];
            for (int row = 0; row < 7; ++row) {
                if (bits & (1U << row)) {
                    kuro_fb_fill_rect(fb, cx + col * scale, y + row * scale, scale, scale, color);
                }
            }
        }
        cx += 6 * scale;
    }
}

void kuro_fb_draw_text_centered(kuro_fb_t *fb, int y, const char *s, int scale, uint8_t color) {
    int w = kuro_fb_text_width(s, scale);
    kuro_fb_draw_text(fb, (KURO_FB_WIDTH - w) / 2, y, s, scale, color);
}

#include "kuro_clock_font.h"

static void draw_mono_mask(kuro_fb_t *fb, int x, int y, const uint8_t *mask, int w, int h, uint8_t fg_color) {
    int stride = (w + 7) / 8;
    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) {
            uint8_t byte = mask[row * stride + (col >> 3)];
            if (byte & (0x80 >> (col & 7))) {
                kuro_fb_set_pixel(fb, x + col, y + row, fg_color);
            }
        }
    }
}

void kuro_fb_draw_big_time(kuro_fb_t *fb, int x, int y, int hour, int minute, bool valid, uint8_t fg_color) {
    if (!fb) return;
    if (!valid) {
        /* Draw "--:--" cleanly in the safe zone */
        kuro_fb_fill_rect(fb, x + 4,  y + 14, 14, 5, fg_color);
        kuro_fb_fill_rect(fb, x + 26, y + 14, 14, 5, fg_color);
        draw_mono_mask(fb, x + 46, y, kuro_big_colon, KURO_BIG_COLON_W, KURO_BIG_DIGIT_H, fg_color);
        kuro_fb_fill_rect(fb, x + 62, y + 14, 14, 5, fg_color);
        kuro_fb_fill_rect(fb, x + 84, y + 14, 14, 5, fg_color);
        return;
    }
    int h1 = (hour / 10) % 10;
    int h2 = hour % 10;
    int m1 = (minute / 10) % 10;
    int m2 = minute % 10;
    int cx = x;
    draw_mono_mask(fb, cx, y, kuro_big_digits[h1], KURO_BIG_DIGIT_W, KURO_BIG_DIGIT_H, fg_color);
    cx += KURO_BIG_DIGIT_W + 2;
    draw_mono_mask(fb, cx, y, kuro_big_digits[h2], KURO_BIG_DIGIT_W, KURO_BIG_DIGIT_H, fg_color);
    cx += KURO_BIG_DIGIT_W + 2;
    draw_mono_mask(fb, cx, y, kuro_big_colon, KURO_BIG_COLON_W, KURO_BIG_DIGIT_H, fg_color);
    cx += KURO_BIG_COLON_W + 2;
    draw_mono_mask(fb, cx, y, kuro_big_digits[m1], KURO_BIG_DIGIT_W, KURO_BIG_DIGIT_H, fg_color);
    cx += KURO_BIG_DIGIT_W + 2;
    draw_mono_mask(fb, cx, y, kuro_big_digits[m2], KURO_BIG_DIGIT_W, KURO_BIG_DIGIT_H, fg_color);
}

void kuro_fb_draw_cjk_date(kuro_fb_t *fb, int x, int y, int month, int day, int weekday_mon0, bool valid, uint8_t fg_color) {
    if (!fb) return;
    if (!valid) {
        kuro_fb_draw_text(fb, x + 6, y + 2, "SYNC TIME", 1, fg_color);
        return;
    }
    int cx = x;
    /* Month (1-2 digits) */
    if (month >= 10) {
        draw_mono_mask(fb, cx, y, kuro_sm_digits[(month / 10) % 10], 8, 12, fg_color);
        cx += 8;
    }
    draw_mono_mask(fb, cx, y, kuro_sm_digits[month % 10], 8, 12, fg_color);
    cx += 9;
    /* 月 */
    draw_mono_mask(fb, cx, y, kuro_cjk_12x12[KURO_CJK_YUE], 12, 12, fg_color);
    cx += 13;
    /* Day (1-2 digits) */
    if (day >= 10) {
        draw_mono_mask(fb, cx, y, kuro_sm_digits[(day / 10) % 10], 8, 12, fg_color);
        cx += 8;
    }
    draw_mono_mask(fb, cx, y, kuro_sm_digits[day % 10], 8, 12, fg_color);
    cx += 9;
    /* 日 */
    draw_mono_mask(fb, cx, y, kuro_cjk_12x12[KURO_CJK_RI], 12, 12, fg_color);
    cx += 17; /* clean visual gap before weekday */
    /* 周 + 一..六 / 日 */
    draw_mono_mask(fb, cx, y, kuro_cjk_12x12[KURO_CJK_ZHOU], 12, 12, fg_color);
    cx += 13;
    static const int wk_map[7] = {
        KURO_CJK_YI, KURO_CJK_ER, KURO_CJK_SAN, KURO_CJK_SI,
        KURO_CJK_WU, KURO_CJK_LIU, KURO_CJK_RI
    };
    int wk_idx = (weekday_mon0 >= 0 && weekday_mon0 <= 6) ? wk_map[weekday_mon0] : KURO_CJK_YI;
    draw_mono_mask(fb, cx, y, kuro_cjk_12x12[wk_idx], 12, 12, fg_color);
}
