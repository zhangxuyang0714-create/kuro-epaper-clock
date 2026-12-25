#ifndef KURO_GFX_1BIT_H
#define KURO_GFX_1BIT_H

#include <stdbool.h>
#include <stdint.h>

#define KURO_FB_WIDTH   200
#define KURO_FB_HEIGHT  200
#define KURO_FB_STRIDE  25
#define KURO_FB_BYTES   5000

#define KURO_COLOR_BLACK 0
#define KURO_COLOR_WHITE 1

typedef struct {
    uint8_t buf[KURO_FB_BYTES];
} kuro_fb_t;

void kuro_fb_clear(kuro_fb_t *fb, uint8_t color);
void kuro_fb_set_pixel(kuro_fb_t *fb, int x, int y, uint8_t color);
uint8_t kuro_fb_get_pixel(const kuro_fb_t *fb, int x, int y);
void kuro_fb_draw_hline(kuro_fb_t *fb, int x, int y, int w, uint8_t color);
void kuro_fb_draw_vline(kuro_fb_t *fb, int x, int y, int h, uint8_t color);
void kuro_fb_draw_rect(kuro_fb_t *fb, int x, int y, int w, int h, uint8_t color);
void kuro_fb_fill_rect(kuro_fb_t *fb, int x, int y, int w, int h, uint8_t color);
void kuro_fb_fill_circle(kuro_fb_t *fb, int cx, int cy, int r, uint8_t color);
void kuro_fb_draw_circle(kuro_fb_t *fb, int cx, int cy, int r, uint8_t color);
void kuro_fb_blit_1bit(kuro_fb_t *fb, int dst_x, int dst_y,
                       const uint8_t *src, int src_w, int src_h, int src_stride);

/* Crisp integer-scaled 5x7 ASCII bitmap text (zero anti-aliasing, zero external font deps) */
int  kuro_fb_text_width(const char *s, int scale);
void kuro_fb_draw_text(kuro_fb_t *fb, int x, int y, const char *s, int scale, uint8_t color);
void kuro_fb_draw_text_centered(kuro_fb_t *fb, int y, const char *s, int scale, uint8_t color);

/* V2 Full-Screen Clock Dynamic Overlay Fonts (strict 1-bit, zero anti-aliasing) */
void kuro_fb_draw_big_time(kuro_fb_t *fb, int x, int y, int hour, int minute, bool valid, uint8_t fg_color);
void kuro_fb_draw_cjk_date(kuro_fb_t *fb, int x, int y, int month, int day, int weekday_mon0, bool valid, uint8_t fg_color);

#endif /* KURO_GFX_1BIT_H */
