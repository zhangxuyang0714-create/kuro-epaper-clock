#include "kuro_ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* V2 Full-Screen Clock Safe Dynamic Overlay Coordinates:
 * Guaranteed 100% solid background in all 24 scenes:
 *   x in [8, 120) (112 px = 14 bytes), y in [52, 108) (56 px)
 *   - Time rect (HH:MM):  x=8..119, y=52..88  (height 36 px)
 *   - Date rect (M月D日): x=8..119, y=90..107 (height 18 px)
 */
#define KURO_CLOCK_TIME_X 14
#define KURO_CLOCK_TIME_Y 54
#define KURO_CLOCK_DATE_X 14
#define KURO_CLOCK_DATE_Y 92

void kuro_ui_render_clock_time_only(kuro_fb_t *fb, const kuro_ui_model_t *m, bool is_night) {
    uint8_t bg = is_night ? KURO_COLOR_BLACK : KURO_COLOR_WHITE;
    uint8_t fg = is_night ? KURO_COLOR_WHITE : KURO_COLOR_BLACK;
    /* Clear only the byte-aligned time rect inside the safe zone */
    kuro_fb_fill_rect(fb, KURO_TEXT_SAFE_X0, KURO_TEXT_SAFE_Y0, KURO_TEXT_SAFE_W, 36, bg);
    kuro_fb_draw_big_time(fb, KURO_CLOCK_TIME_X, KURO_CLOCK_TIME_Y,
                          m->now.hour, m->now.minute, m->now.valid, fg);
}

void kuro_ui_render_clock_date_only(kuro_fb_t *fb, const kuro_ui_model_t *m, bool is_night) {
    uint8_t bg = is_night ? KURO_COLOR_BLACK : KURO_COLOR_WHITE;
    uint8_t fg = is_night ? KURO_COLOR_WHITE : KURO_COLOR_BLACK;
    /* Clear only the byte-aligned date rect inside the safe zone */
    kuro_fb_fill_rect(fb, KURO_TEXT_SAFE_X0, KURO_TEXT_SAFE_Y0 + 36, KURO_TEXT_SAFE_W, 20, bg);
    int wk = m->now.valid ? kuro_weekday_monday0(m->now.year, m->now.month, m->now.day) : 0;
    kuro_fb_draw_cjk_date(fb, KURO_CLOCK_DATE_X, KURO_CLOCK_DATE_Y,
                          m->now.month, m->now.day, wk, m->now.valid, fg);
}

static void render_page_clock(kuro_fb_t *fb, const kuro_ui_model_t *m) {
    /* Full-screen 200x200 seasonal picture-book background + dynamic time/date overlay.
     * ZERO battery icon, ZERO battery %, ZERO status bar, ZERO divider line.
     */
    const kuro_scene_desc_t *sc = kuro_pick_scene_for_time(&m->now, m->lat_deg, m->lon_deg, m->tz_offset_min);
    memcpy(fb->buf, sc->bitmap, KURO_FB_BYTES);

    kuro_ui_render_clock_time_only(fb, m, sc->is_night);
    kuro_ui_render_clock_date_only(fb, m, sc->is_night);
}

static void render_page_calendar(kuro_fb_t *fb, const kuro_ui_model_t *m) {
    kuro_fb_clear(fb, KURO_COLOR_WHITE);
    int y = m->now.valid ? m->now.year : 2026;
    int mo = m->now.valid ? m->now.month : 12;
    int today = m->now.valid ? m->now.day : 0;

    char hdr[20];
    snprintf(hdr, sizeof(hdr), "%04d.%02d", y, mo);
    kuro_fb_draw_text_centered(fb, 18, hdr, 2, KURO_COLOR_BLACK);

    /* 7 columns symmetrically centered on x=100 (centers: 22,48,74,100,126,152,178) */
    const char *wk = "MTWTFSS";
    for (int i = 0; i < 7; ++i) {
        int col_cx = 22 + i * 26;
        char c[2] = {wk[i], 0};
        kuro_fb_draw_text(fb, col_cx - 2, 46, c, 1, KURO_COLOR_BLACK);
    }
    kuro_fb_draw_hline(fb, 12, 57, 176, KURO_COLOR_BLACK);

    int first_wk = kuro_weekday_monday0(y, mo, 1);
    int dim = kuro_days_in_month(y, mo);
    int num_rows = (first_wk + dim + 6) / 7;
    int row_step = (num_rows >= 6) ? 22 : 24;
    int grid_h = (num_rows - 1) * row_step + 7;
    int y0 = 64 + (122 - grid_h) / 2; /* Vertically centered in [64, 186) */

    int col = first_wk, row = 0;
    for (int d = 1; d <= dim; ++d) {
        int col_cx = 22 + col * 26;
        int cy = y0 + row * row_step;
        char ds[16];
        snprintf(ds, sizeof(ds), "%d", d);
        int tx = col_cx - kuro_fb_text_width(ds, 1) / 2;
        if (d == today) {
            kuro_fb_fill_circle(fb, col_cx, cy + 3, 9, KURO_COLOR_BLACK);
            kuro_fb_draw_text(fb, tx, cy, ds, 1, KURO_COLOR_WHITE);
        } else {
            kuro_fb_draw_text(fb, tx, cy, ds, 1, KURO_COLOR_BLACK);
        }
        if (++col == 7) { col = 0; row++; }
    }
}

static void render_page_year_progress(kuro_fb_t *fb, const kuro_ui_model_t *m) {
    kuro_fb_clear(fb, KURO_COLOR_WHITE);
    int y = m->now.valid ? m->now.year : 2026;
    kuro_year_progress_t yp = m->now.valid
        ? kuro_calc_year_progress(m->now.year, m->now.month, m->now.day)
        : (kuro_year_progress_t){0, 365, 0};

    char buf[32];
    snprintf(buf, sizeof(buf), "%04d YEAR PROGRESS", y);
    kuro_fb_draw_text_centered(fb, 12, buf, 1, KURO_COLOR_BLACK);

    snprintf(buf, sizeof(buf), "%d.%d%%", yp.percent_x10 / 10, yp.percent_x10 % 10);
    kuro_fb_draw_text_centered(fb, 28, buf, 4, KURO_COLOR_BLACK);

    const int cols = 25, ox = 13, oy = 68, step = 7, sz = 5;
    for (int i = 0; i < yp.total_days; ++i) {
        int r = i / cols, c = i % cols;
        int x = ox + c * step, y0 = oy + r * step;
        if (i < yp.elapsed_days) kuro_fb_fill_rect(fb, x, y0, sz, sz, KURO_COLOR_BLACK);
        else kuro_fb_draw_rect(fb, x, y0, sz, sz, KURO_COLOR_BLACK);
    }

    snprintf(buf, sizeof(buf), "DAY %d / %d", yp.elapsed_days, yp.total_days);
    kuro_fb_draw_text_centered(fb, 180, buf, 1, KURO_COLOR_BLACK);
}

static void render_page_sunrise_sunset(kuro_fb_t *fb, const kuro_ui_model_t *m) {
    kuro_fb_clear(fb, KURO_COLOR_WHITE);
    kuro_fb_draw_text_centered(fb, 12, "SUNRISE / SUNSET", 1, KURO_COLOR_BLACK);

    for (int deg = 200; deg <= 340; deg += 7) {
        double rad = deg * 3.14159265 / 180.0;
        int x = 100 + (int)(78.0 * cos(rad));
        int y = 108 + (int)(66.0 * sin(rad));
        kuro_fb_fill_rect(fb, x, y, 2, 2, KURO_COLOR_BLACK);
    }
    kuro_fb_draw_circle(fb, 144, 58, 10, KURO_COLOR_BLACK);
    kuro_fb_draw_hline(fb, 14, 96, 172, KURO_COLOR_BLACK);

    kuro_solar_t sol = m->now.valid
        ? kuro_calc_solar(m->now.year, m->now.month, m->now.day, m->lat_deg, m->lon_deg, m->tz_offset_min)
        : (kuro_solar_t){KURO_SOLAR_NORMAL, 0, 0, 0};

    kuro_fb_draw_text(fb, 16, 108, "SUNRISE", 1, KURO_COLOR_BLACK);
    kuro_fb_draw_text(fb, 134, 108, "SUNSET", 1, KURO_COLOR_BLACK);

    char s1[20], s2[20], s3[36];
    if (!m->now.valid) {
        snprintf(s1, sizeof(s1), "--:--");
        snprintf(s2, sizeof(s2), "--:--");
        snprintf(s3, sizeof(s3), "DAYLIGHT --H --M");
    } else if (sol.status == KURO_SOLAR_POLAR_DAY) {
        snprintf(s1, sizeof(s1), "24H");
        snprintf(s2, sizeof(s2), "DAY");
        snprintf(s3, sizeof(s3), "POLAR DAY");
    } else if (sol.status == KURO_SOLAR_POLAR_NIGHT) {
        snprintf(s1, sizeof(s1), "0H");
        snprintf(s2, sizeof(s2), "NIGHT");
        snprintf(s3, sizeof(s3), "POLAR NIGHT");
    } else {
        snprintf(s1, sizeof(s1), "%02d:%02d", sol.sunrise_min / 60, sol.sunrise_min % 60);
        snprintf(s2, sizeof(s2), "%02d:%02d", sol.sunset_min / 60, sol.sunset_min % 60);
        snprintf(s3, sizeof(s3), "DAYLIGHT %dH %02dM", sol.daylight_min / 60, sol.daylight_min % 60);
    }
    kuro_fb_draw_text(fb, 16, 126, s1, 2, KURO_COLOR_BLACK);
    kuro_fb_draw_text(fb, 118, 126, s2, 2, KURO_COLOR_BLACK);
    kuro_fb_draw_text_centered(fb, 172, s3, 1, KURO_COLOR_BLACK);
}

static void render_page_temp_humidity(kuro_fb_t *fb, const kuro_ui_model_t *m) {
    kuro_fb_clear(fb, KURO_COLOR_WHITE);
    kuro_fb_draw_text_centered(fb, 14, "ROOM ENVIRONMENT", 1, KURO_COLOR_BLACK);
    char tbuf[20], hbuf[20];
    if (m->env_valid) {
        int t_abs = m->temp_c_x10 < 0 ? -m->temp_c_x10 : m->temp_c_x10;
        snprintf(tbuf, sizeof(tbuf), "%s%d.%d C", m->temp_c_x10 < 0 ? "-" : "", t_abs / 10, t_abs % 10);
        snprintf(hbuf, sizeof(hbuf), "%d%% RH", m->rh_x10 / 10);
    } else {
        snprintf(tbuf, sizeof(tbuf), "--.- C");
        snprintf(hbuf, sizeof(hbuf), "--%% RH");
    }
    kuro_fb_draw_text_centered(fb, 56, tbuf, 4, KURO_COLOR_BLACK);
    kuro_fb_draw_text_centered(fb, 118, hbuf, 3, KURO_COLOR_BLACK);
    kuro_fb_draw_hline(fb, 40, 164, 120, KURO_COLOR_BLACK);
    kuro_fb_draw_text_centered(fb, 174, "SHTC3 30M SAMPLE", 1, KURO_COLOR_BLACK);
}

typedef struct { const uint8_t *data; int w, h; } label_t;
#include "status_labels.h"

static void label(kuro_fb_t *fb, int x, int y, label_t l) {
    kuro_fb_blit_1bit(fb, x, y, l.data, l.w, l.h, (l.w+7)/8);
}

static void render_page_battery_maint(kuro_fb_t *fb, const kuro_ui_model_t *m) {
    kuro_fb_clear(fb, KURO_COLOR_WHITE);
    char buf[40];
    if (m->ap_active) {
        label(fb, 44, 12, lbl_portal);
        kuro_fb_draw_hline(fb, 10, 38, 180, 0);
        label(fb, 12, 53, lbl_network);
        label(fb, 12, 81, lbl_pass);
        kuro_fb_draw_text(fb, 60, 55, m->ap_ssid, 2, 0);
        kuro_fb_draw_text(fb, 60, 83, m->ap_pass, 2, 0);
        label(fb, 65, 115, lbl_web);
        kuro_fb_draw_text_centered(fb, 138, "192.168.4.1", 2, 0);
        label(fb, 44, 171, lbl_expire);
        return;
    }
    label(fb, 10, 8, lbl_title);
    snprintf(buf, sizeof(buf), "KURO  V%s", m->fw_version ? m->fw_version : "--");
    kuro_fb_draw_text(fb, 190-kuro_fb_text_width(buf,1), 14, buf, 1, 0);
    kuro_fb_draw_hline(fb, 10, 32, 180, 0);
    kuro_fb_draw_rect(fb, 11, 46, 44, 24, 0);
    kuro_fb_draw_rect(fb, 12, 47, 42, 22, 0);
    kuro_fb_fill_rect(fb, 55, 53, 4, 10, 0);
    if (m->bat_valid) {
        kuro_fb_fill_rect(fb, 15, 50, (m->bat_pct*36+50)/100, 16, 0);
        snprintf(buf, sizeof(buf), "%u%%", m->bat_pct);
    } else strcpy(buf, "--%");
    kuro_fb_draw_text(fb, 68, 48, buf, 3, 0);
    unsigned cv = (m->bat_mv+5U)/10U;
    if (m->bat_valid) snprintf(buf, sizeof(buf), "%u.%02u V", cv/100, cv%100);
    else strcpy(buf, "--.-- V");
    kuro_fb_draw_text(fb, 190-kuro_fb_text_width(buf,1), 55, buf, 1, 0);
    label(fb, 10, 85, lbl_led);
    if (m->led_alert_enabled) {
        snprintf(buf,sizeof(buf), "%u%% / %u%%", m->led_warn_pct, m->led_crit_pct);
        kuro_fb_draw_text(fb,190-kuro_fb_text_width(buf,1),90,buf,1,0);
    } else label(fb, 190-lbl_off.w, 85, lbl_off);

    const label_t *status = NULL;
    switch (m->sync_status) {
        case SYNC_SETUP: status=&lbl_setup; break;
        case SYNC_DISABLED: status=&lbl_disabled; break;
        case SYNC_PENDING: status=&lbl_pending; break;
        case SYNC_LOW: status=&lbl_low; break;
        case SYNC_RETRY: status=&lbl_retry; break;
        case SYNC_FAILED: status=&lbl_fail; break;
        case SYNC_ACTIVE: status=&lbl_running; break;
        case SYNC_ADC_ERROR: status=&lbl_bad; break;
        case SYNC_LAST: case SYNC_OK: break;
    }
    label(fb, 10, 112, status ? lbl_state : m->sync_status==SYNC_OK ? lbl_done : lbl_last);
    if (status) label(fb,190-status->w,112,*status);
    else kuro_fb_draw_text(fb,190-kuro_fb_text_width(m->last_sync_label,1),117,m->last_sync_label,1,0);

    kuro_fb_draw_rect(fb,KURO_AP_X,KURO_ACTION_Y,KURO_ACTION_W,KURO_ACTION_H,0);
    kuro_fb_fill_rect(fb,KURO_SYNC_X,KURO_ACTION_Y,KURO_ACTION_W,KURO_ACTION_H,0);
    label(fb,KURO_AP_X+(KURO_ACTION_W-lbl_ap.w)/2,154,lbl_ap);
    label(fb,KURO_SYNC_X+(KURO_ACTION_W-lbl_sync.w)/2,154,lbl_sync);
    label(fb,(200-lbl_hint.w)/2,184,lbl_hint);
}

void kuro_ui_render_page(kuro_fb_t *fb, kuro_page_t page, const kuro_ui_model_t *m) {
    switch (page) {
        case KURO_PAGE_CLOCK:          render_page_clock(fb, m); break;
        case KURO_PAGE_CALENDAR:       render_page_calendar(fb, m); break;
        case KURO_PAGE_YEAR_PROGRESS:  render_page_year_progress(fb, m); break;
        case KURO_PAGE_SUNRISE_SUNSET: render_page_sunrise_sunset(fb, m); break;
        case KURO_PAGE_TEMP_HUMIDITY:  render_page_temp_humidity(fb, m); break;
        case KURO_PAGE_BATTERY_MAINT:  render_page_battery_maint(fb, m); break;
        default:                       render_page_clock(fb, m); break;
    }
}

void kuro_ui_render_shutdown(kuro_fb_t *fb, bool low_battery_shutdown) {
    /* Static full-screen sleeping Kuro (Winter Deep Snow Night) so screen never freezes on an outdated clock */
    const kuro_scene_desc_t *sc = kuro_get_scene(KURO_SEASON_WINTER, 2, true);
    memcpy(fb->buf, sc->bitmap, KURO_FB_BYTES);
    kuro_fb_fill_rect(fb, KURO_TEXT_SAFE_X0, KURO_TEXT_SAFE_Y0, KURO_TEXT_SAFE_W, KURO_TEXT_SAFE_H, KURO_COLOR_BLACK);
    kuro_fb_draw_text(fb, 14, 62, low_battery_shutdown ? "LOW BATTERY" : "SLEEPING...", 1, KURO_COLOR_WHITE);
    kuro_fb_draw_text(fb, 14, 82, low_battery_shutdown ? "PLEASE CHARGE" : "PRESS PWR", 1, KURO_COLOR_WHITE);
}
