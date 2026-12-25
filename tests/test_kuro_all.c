#include <stddef.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gfx_1bit.h"
#include "kuro_maint.h"
#include "kuro_scenes_1bit.h"
#include "kuro_settings.h"
#include "kuro_ui.h"
#include "power_manager.h"
#include "time_service.h"

static int g_passed = 0;

static void suite_ok(const char *name) {
    g_passed++;
    printf("[PASS] Suite %02d: %s\n", g_passed, name);
}

static void test_01_leap_and_calendar(void) {
    assert(kuro_is_leap_year(2000) == true);
    assert(kuro_is_leap_year(2024) == true);
    assert(kuro_is_leap_year(2026) == false);
    assert(kuro_is_leap_year(2100) == false);
    assert(kuro_days_in_month(2024, 2) == 29);
    assert(kuro_days_in_month(2026, 2) == 28);
    assert(kuro_weekday_monday0(2026, 12, 9) == 2); /* Wed */
    suite_ok("Leap year & calendar boundaries (2000/2024/2026/2100)");
}

static void test_02_year_progress(void) {
    kuro_year_progress_t y1 = kuro_calc_year_progress(2026, 1, 1);
    assert(y1.elapsed_days == 0 && y1.total_days == 365 && y1.percent_x10 == 0);
    kuro_year_progress_t y2 = kuro_calc_year_progress(2024, 12, 31);
    assert(y2.elapsed_days == 365 && y2.total_days == 366);
    kuro_year_progress_t y3 = kuro_calc_year_progress(2026, 12, 9);
    assert(y3.elapsed_days == 342 && y3.total_days == 365);
    suite_ok("Year progress daily calculation & leap year handling");
}

static void test_03_solar_and_polar(void) {
    kuro_solar_t win = kuro_calc_solar(2026, 12, 9, 35.0, 0.0, 0);
    assert(win.status == KURO_SOLAR_NORMAL);
    assert(win.sunrise_min >= 408 && win.sunrise_min <= 420);
    assert(win.sunset_min  >= 1002 && win.sunset_min <= 1015);

    kuro_solar_t sum = kuro_calc_solar(2026, 6, 21, 35.0, 0.0, 0);
    assert(sum.status == KURO_SOLAR_NORMAL);
    assert(sum.sunset_min > win.sunset_min + 120);

    kuro_datetime_t dt_before_sr = {2026, 12, 9, win.sunrise_min / 60, (win.sunrise_min % 60) - 1, 0, true};
    kuro_datetime_t dt_at_sr     = {2026, 12, 9, win.sunrise_min / 60, win.sunrise_min % 60, 0, true};
    kuro_datetime_t dt_before_ss = {2026, 12, 9, win.sunset_min / 60, (win.sunset_min % 60) - 1, 0, true};
    kuro_datetime_t dt_at_ss     = {2026, 12, 9, win.sunset_min / 60, win.sunset_min % 60, 0, true};
    assert(kuro_is_night_time(&dt_before_sr, &win) == true);
    assert(kuro_is_night_time(&dt_at_sr, &win)     == false);
    assert(kuro_is_night_time(&dt_before_ss, &win) == false);
    assert(kuro_is_night_time(&dt_at_ss, &win)     == true);

    kuro_solar_t pday = kuro_calc_solar(2026, 6, 21, 69.65, 18.96, 120);
    assert(pday.status == KURO_SOLAR_POLAR_DAY);
    assert(kuro_is_night_time(&dt_at_ss, &pday) == false);
    assert(kuro_seconds_until_next_solar_transition(&dt_at_sr, &pday) == 0);

    kuro_solar_t pnight = kuro_calc_solar(2026, 12, 21, 69.65, 18.96, 60);
    assert(pnight.status == KURO_SOLAR_POLAR_NIGHT);
    assert(kuro_is_night_time(&dt_at_sr, &pnight) == true);
    assert(kuro_seconds_until_next_solar_transition(&dt_at_sr, &pnight) == 0);
    suite_ok("Offline NOAA sunrise/sunset, winter/summer shift & polar day/night");
}

static void test_04_24_scenes_integrity_and_safe_zone(void) {
    assert(KURO_SCENE_COUNT == 24);
    assert(KURO_SCENE_BYTES == 5000);
    for (int i = 0; i < KURO_SCENE_COUNT; i++) {
        const kuro_scene_desc_t *sc = &kuro_scenes[i];
        assert(sc->bitmap != NULL);
        uint8_t expect_byte = sc->is_night ? 0x00 : 0xFF;
        for (int y = KURO_TEXT_SAFE_Y0; y < KURO_TEXT_SAFE_Y0 + KURO_TEXT_SAFE_H; y++) {
            for (int bx = KURO_TEXT_SAFE_X0 / 8; bx < (KURO_TEXT_SAFE_X0 + KURO_TEXT_SAFE_W) / 8; bx++) {
                assert(sc->bitmap[y * KURO_SCENE_STRIDE + bx] == expect_byte);
            }
        }
    }
    suite_ok("24 full-screen 200x200 1-bit scenes integrity & clean safe text zone");
}

static void test_05_rtc_state_crc32(void) {
    kuro_rtc_state_t st;
    kuro_rtc_state_init_default(&st);
    assert(st.schema_ver == KURO_RTC_STATE_VER);
    assert(kuro_rtc_state_validate(&st) == true);
    st.current_page = 3;
    assert(kuro_rtc_state_validate(&st) == false);
    kuro_rtc_state_seal(&st);
    assert(kuro_rtc_state_validate(&st) == true);
    st.current_page = 9;
    st.crc32 = kuro_crc32((const uint8_t *)&st, (uint32_t)offsetof(kuro_rtc_state_t, crc32));
    assert(kuro_rtc_state_validate(&st) == false);
    suite_ok("RTC retained state magic + schema_ver=3 + CRC32 integrity");
}

static void test_06_green_led_low_bat_state_machine(void) {
    kuro_rtc_state_t st;
    kuro_settings_t cfg;
    kuro_rtc_state_init_default(&st);
    kuro_settings_set_defaults(&cfg);

    kuro_battery_update_filter(&st, &cfg, true, 85, 4050);
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_OFF);
    assert(kuro_is_safe_shutdown_battery(&st) == false);

    kuro_battery_update_filter(&st, &cfg, true, 18, 3680);
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_OFF);

    kuro_rtc_state_init_default(&st);
    kuro_battery_update_filter(&st, &cfg, true, 18, 3680);
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_OFF);
    kuro_battery_update_filter(&st, &cfg, true, 17, 3670);
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_WARN_1BLINK);

    kuro_battery_update_filter(&st, &cfg, true, 8, 3520);
    kuro_battery_update_filter(&st, &cfg, true, 6, 3490);
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_WARN_1BLINK);
    kuro_battery_update_filter(&st, &cfg, true, 7, 3480);
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_CRIT_2BLINK);

    cfg.led_alert_enabled = 0;
    assert(kuro_calc_green_led_alert(&st, &cfg) == KURO_LED_ALERT_OFF);
    cfg.led_alert_enabled = 1;

    kuro_battery_update_filter(&st, &cfg, true, 2, 3340);
    assert(kuro_is_safe_shutdown_battery(&st) == true);
    suite_ok("Green LED low-battery state machine (OFF / 1-blink / 2-blink / shutdown)");
}

static void test_07_clock_partial_refresh_planner(void) {
    kuro_rtc_state_t st;
    kuro_rtc_state_init_default(&st);
    assert(kuro_plan_clock_refresh(&st, true, 22, false, 342, 10, 24, 30, false) == KURO_REFRESH_FULL);

    st.last_rendered_scene_idx = 22;
    st.last_rendered_is_night = 0;
    st.last_rendered_yday = 342;
    st.last_rendered_hour = 10;
    st.last_rendered_minute = 24;
    st.partial_refresh_count = 1;

    assert(kuro_plan_clock_refresh(&st, true, 22, false, 342, 10, 24, 30, false) == KURO_REFRESH_NONE);
    assert(kuro_plan_clock_refresh(&st, true, 22, false, 342, 10, 25, 30, false) == KURO_REFRESH_PARTIAL_TIME);
    assert(kuro_plan_clock_refresh(&st, true, 22, false, 343, 0, 0, 30, false) == KURO_REFRESH_PARTIAL_TIME_DATE);
    assert(kuro_plan_clock_refresh(&st, true, 23, true, 342, 16, 48, 30, false) == KURO_REFRESH_FULL);
    assert(kuro_plan_clock_refresh(&st, true, 20, false, 343, 0, 0, 30, false) == KURO_REFRESH_FULL);
    /* Corrupted FB integrity -> MUST force FULL even for normal minute tick */
    assert(kuro_plan_clock_refresh(&st, false, 22, false, 342, 10, 25, 30, false) == KURO_REFRESH_FULL);
    st.partial_fail_count = 2;
    assert(kuro_plan_clock_refresh(&st, true, 22, false, 342, 10, 25, 30, false) == KURO_REFRESH_FULL);
    suite_ok("Clock refresh planner (partial-time / partial-date / FB-CRC-fail / recovery)");
}

static void test_08_zero_home_battery_display_invariant(void) {
    kuro_fb_t fb_hi, fb_low, fb_crit;
    kuro_ui_model_t m;
    memset(&m, 0, sizeof(m));
    m.now = (kuro_datetime_t){2026, 5, 10, 10, 24, 0, true};
    m.lat_deg = 35.0; m.lon_deg = 0.0; m.tz_offset_min = 0;
    m.bat_valid = true;

    m.bat_pct = 95; m.bat_mv = 4150;
    kuro_ui_render_page(&fb_hi, KURO_PAGE_CLOCK, &m);
    m.bat_pct = 15; m.bat_mv = 3650;
    kuro_ui_render_page(&fb_low, KURO_PAGE_CLOCK, &m);
    m.bat_pct = 6;  m.bat_mv = 3480;
    kuro_ui_render_page(&fb_crit, KURO_PAGE_CLOCK, &m);

    assert(memcmp(fb_hi.buf, fb_low.buf, KURO_FB_BYTES) == 0);
    assert(memcmp(fb_hi.buf, fb_crit.buf, KURO_FB_BYTES) == 0);
    suite_ok("Zero home battery display invariant (95% == 15% == 6% byte-identical)");
}

static void test_09_partial_refresh_pixel_isolation(void) {
    kuro_fb_t fb1, fb2;
    kuro_ui_model_t m;
    memset(&m, 0, sizeof(m));
    m.now = (kuro_datetime_t){2026, 12, 9, 22, 47, 0, true};
    m.lat_deg = 35.0; m.lon_deg = 0.0; m.tz_offset_min = 0;

    kuro_ui_render_page(&fb1, KURO_PAGE_CLOCK, &m);
    memcpy(&fb2, &fb1, sizeof(fb1));

    m.now.minute = 48;
    kuro_ui_render_clock_time_only(&fb2, &m, true);

    int changed_inside = 0;
    for (int y = 0; y < KURO_FB_HEIGHT; y++) {
        for (int x = 0; x < KURO_FB_WIDTH; x++) {
            uint8_t p1 = kuro_fb_get_pixel(&fb1, x, y);
            uint8_t p2 = kuro_fb_get_pixel(&fb2, x, y);
            bool inside = (x >= KURO_TEXT_SAFE_X0 && x < KURO_TEXT_SAFE_X0 + KURO_TEXT_SAFE_W &&
                           y >= KURO_TEXT_SAFE_Y0 && y < KURO_TEXT_SAFE_Y0 + 36);
            if (!inside) {
                assert(p1 == p2);
            } else if (p1 != p2) {
                changed_inside++;
            }
        }
    }
    assert(changed_inside > 20);
    suite_ok("Partial refresh pixel isolation (0 pixels touched outside time rect)");
}

static void test_10_touch_policy(void) {
    assert(kuro_should_enable_touch_window(KURO_WAKE_RTC_ALARM, KURO_PAGE_CLOCK) == false);
    assert(kuro_should_enable_touch_window(KURO_WAKE_INTERNAL_TIMER, KURO_PAGE_BATTERY_MAINT) == false);
    assert(kuro_should_enable_touch_window(KURO_WAKE_COLD_BOOT, KURO_PAGE_BATTERY_MAINT) == false);
    assert(kuro_should_enable_touch_window(KURO_WAKE_BOOT_BTN, KURO_PAGE_BATTERY_MAINT) == true);
    assert(kuro_should_enable_touch_window(KURO_WAKE_PWR_BTN, KURO_PAGE_CLOCK) == false);
    assert(!kuro_should_enable_touch_window(KURO_WAKE_BOOT_BTN, KURO_PAGE_CALENDAR));
    suite_ok("Touch strictly disabled on RTC/timer/cold wake & enabled only on button wake");
}

static void test_11_bounded_rtc_alarm_fault(void) {
    kuro_rtc_state_t st;
    kuro_rtc_state_init_default(&st);
    assert(kuro_record_rtc_alarm_fault(&st, true) == false);
    assert(kuro_record_rtc_alarm_fault(&st, true) == false);
    assert(kuro_record_rtc_alarm_fault(&st, true) == true);
    assert(st.rtc_fallback_timer == 1);
    suite_ok("Bounded RTC alarm stuck-INT recovery fallback");
}

static void test_12_settings_and_json_security(void) {
    kuro_settings_t cfg;
    kuro_settings_set_defaults(&cfg);
    assert(cfg.lat_deg == 0 && cfg.lon_deg == 0 && cfg.tz_offset_min == 0);
    assert(!cfg.wifi_ssid[0] && !cfg.wifi_pass[0]);
    cfg.led_warn_pct = 15;
    cfg.led_crit_pct = 20;
    cfg.led_blink_ms = 999;
    snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "fixture-network");
    snprintf(cfg.wifi_pass, sizeof(cfg.wifi_pass), "test-only-value-a");
    kuro_settings_validate_and_clamp(&cfg);
    assert(cfg.led_crit_pct < cfg.led_warn_pct);
    assert(cfg.led_blink_ms == 300);

    char js[512];
    int n = kuro_settings_export_json_safe(&cfg, js, sizeof(js));
    assert(n > 0);
    assert(!strstr(js, "fixture-network") && !strstr(js, "lat") && !strstr(js, "lon"));
    assert(!strstr(js, "tz_offset") && !strstr(js, "ntp"));
    assert(strstr(js, "test-only-value-a") == NULL);
    assert(strstr(js, "\"led_warn_pct\":15") != NULL);
    assert(strstr(js, "\"wifi_configured\":true") != NULL);
    suite_ok("Settings clamping & secret-free JSON export");
}

static void test_13_day_night_polarity(void) {
    kuro_fb_t fb_day, fb_night;
    kuro_ui_model_t m;
    memset(&m, 0, sizeof(m));
    m.lat_deg = 35.0; m.lon_deg = 0.0; m.tz_offset_min = 0;

    m.now = (kuro_datetime_t){2026, 12, 9, 12, 0, 0, true};
    kuro_ui_render_page(&fb_day, KURO_PAGE_CLOCK, &m);
    m.now = (kuro_datetime_t){2026, 12, 9, 22, 0, 0, true};
    kuro_ui_render_page(&fb_night, KURO_PAGE_CLOCK, &m);

    assert(kuro_fb_get_pixel(&fb_day, 8, 52) == KURO_COLOR_WHITE);
    assert(kuro_fb_get_pixel(&fb_night, 8, 52) == KURO_COLOR_BLACK);
    suite_ok("Day/Night full-screen polarity & contrast verification");
}

static void test_14_utc_to_local_conversion(void) {
    /* Positive offset crossing midnight forward: 2026-12-31 19:30 UTC + UTC+6 -> 2027-01-01 01:30 */
    kuro_datetime_t utc1 = {2026, 12, 31, 19, 30, 45, true};
    kuro_datetime_t loc1;
    kuro_utc_to_local(&utc1, 360, &loc1);
    assert(loc1.year == 2027 && loc1.month == 1 && loc1.day == 1);
    assert(loc1.hour == 1 && loc1.minute == 30 && loc1.second == 45 && loc1.valid == true);

    /* Negative offset crossing midnight backward: 2024-03-01 02:15 UTC + UTC-5 -> 2024-02-29 21:15 (leap day!) */
    kuro_datetime_t utc2 = {2024, 3, 1, 2, 15, 0, true};
    kuro_datetime_t loc2;
    kuro_utc_to_local(&utc2, -300, &loc2);
    assert(loc2.year == 2024 && loc2.month == 2 && loc2.day == 29);
    assert(loc2.hour == 21 && loc2.minute == 15 && loc2.second == 0);

    /* Round-trip epoch */
    int64_t ep = kuro_datetime_to_epoch(&utc1);
    kuro_datetime_t rt;
    kuro_epoch_to_datetime(ep, &rt);
    assert(rt.year == 2026 && rt.month == 12 && rt.day == 31 && rt.hour == 19 && rt.minute == 30 && rt.second == 45);
    suite_ok("V3 Pure C99 UTC <-> Epoch <-> Local timezone (year/leap-day rollover)");
}

static void test_15_rtc_fb_crc32_integrity(void) {
    kuro_rtc_state_t st;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&st);
    kuro_fb_clear(&fb, KURO_COLOR_WHITE);
    assert(kuro_rtc_fb_verify(&st, fb.buf) == false); /* unsealed */

    kuro_rtc_fb_seal(&st, fb.buf);
    assert(st.fb_valid == 1U);
    assert(kuro_rtc_fb_verify(&st, fb.buf) == true);

    /* Flip 1 bit in framebuffer -> MUST fail verification */
    fb.buf[1234] ^= 0x04U;
    assert(kuro_rtc_fb_verify(&st, fb.buf) == false);
    suite_ok("V3 RTC retained framebuffer CRC32 seal & 1-bit corruption detection");
}

static void test_16_unified_wakeup_scheduler(void) {
    /* Clock page at sec=15 -> 45s page tick */
    kuro_wake_plan_t p1 = kuro_schedule_next_wake(KURO_PAGE_CLOCK, 15, 36000, 10000, 86400);
    assert(p1.wake_seconds == 45 && (p1.event_mask & KURO_EVENT_PAGE_TICK) != 0);

    /* Clock page with solar transition in 20s -> clamped to 20s + SOLAR flag */
    kuro_wake_plan_t p2 = kuro_schedule_next_wake(KURO_PAGE_CLOCK, 15, 36000, 20, 86400);
    assert(p2.wake_seconds == 20 && (p2.event_mask & KURO_EVENT_SOLAR) != 0);

    /* Calendar page with 12h to midnight & 5d to sync -> capped by 6h battery safety check */
    kuro_wake_plan_t p3 = kuro_schedule_next_wake(KURO_PAGE_CALENDAR, 10, 43200, 1000, 432000);
    assert(p3.wake_seconds == KURO_BAT_CHECK_MAX_SEC && (p3.event_mask & KURO_EVENT_BAT_CHECK) != 0);

    /* Calendar page with SNTP sync due in 300s -> wakes in 300s with SNTP flag */
    kuro_wake_plan_t p4 = kuro_schedule_next_wake(KURO_PAGE_CALENDAR, 10, 43200, 1000, 300);
    assert(p4.wake_seconds == 300 && (p4.event_mask & KURO_EVENT_SNTP_SYNC) != 0);

    /* Year progress with midnight in 1200s -> wakes at midnight with MIDNIGHT flag */
    kuro_wake_plan_t p5 = kuro_schedule_next_wake(KURO_PAGE_YEAR_PROGRESS, 0, 1200, 5000, 86400);
    assert(p5.wake_seconds == 1200 && (p5.event_mask & KURO_EVENT_MIDNIGHT) != 0);

    /* Temp/Humidity -> 1800s; Battery/Maint -> 900s */
    kuro_wake_plan_t p6 = kuro_schedule_next_wake(KURO_PAGE_TEMP_HUMIDITY, 0, 43200, 5000, 86400);
    assert(p6.wake_seconds == 1800);
    kuro_wake_plan_t p7 = kuro_schedule_next_wake(KURO_PAGE_BATTERY_MAINT, 0, 43200, 5000, 86400);
    assert(p7.wake_seconds == 900);
    suite_ok("V3 Unified wakeup scheduler (tick / midnight / solar / SNTP / battery check)");
}

static void test_17_sntp_sync_policy(void) {
    kuro_rtc_state_t st;
    kuro_settings_t cfg;
    kuro_rtc_state_init_default(&st);
    kuro_settings_set_defaults(&cfg);
    int64_t t0 = 1796800000LL; /* ~2026-12 */

    /* No Wi-Fi SSID configured -> never sync */
    assert(kuro_sync_should_run(&st, &cfg, t0) == false);
    assert(kuro_seconds_until_next_sync(&st, &cfg, t0) == 0);

    snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "HomeAP");
    st.last_bat_valid = 1;
    st.filtered_bat_pct = 15; /* < 20% -> skip sync to save battery */
    assert(kuro_sync_should_run(&st, &cfg, t0) == false);

    st.filtered_bat_pct = 80;
    /* Never synced before -> due immediately */
    assert(kuro_sync_should_run(&st, &cfg, t0) == true);

    /* Synced 3 days ago -> not due yet, remaining = 4 days */
    st.last_sync_epoch = t0 - 3LL * 86400LL;
    assert(kuro_sync_should_run(&st, &cfg, t0) == false);
    assert(kuro_seconds_until_next_sync(&st, &cfg, t0) == 4U * 86400U);

    /* Synced 7 days ago -> due */
    st.last_sync_epoch = t0 - 7LL * 86400LL;
    assert(kuro_sync_should_run(&st, &cfg, t0) == true);

    /* Bounded single next-day retry after failed attempt */
    st.last_sync_epoch = t0 - 8LL * 86400LL;
    st.last_sync_attempt_epoch = t0 - 3600LL; /* failed 1h ago */
    st.sync_retry_pending = 1U;
    assert(kuro_sync_should_run(&st, &cfg, t0) == false);
    assert(kuro_seconds_until_next_sync(&st, &cfg, t0) == 86400U - 3600U);
    assert(kuro_sync_should_run(&st, &cfg, t0 + 86400LL) == true);
    st.sync_retry_pending = 0;
    assert(!kuro_sync_should_run(&st, &cfg, t0 + 86400LL));
    assert(kuro_sync_should_run(&st, &cfg, t0 + 7*86400LL));
    st.sync_requested = 1;
    assert(kuro_seconds_until_next_sync(&st,&cfg,t0)==3);
    assert(kuro_sync_should_run(&st,&cfg,t0));
    st.filtered_bat_pct = 19;
    assert(!kuro_sync_should_run(&st, &cfg, t0));
    suite_ok("V3 Weekly SNTP sync policy (7-day cadence / <20% battery skip / bounded retry)");
}

static void test_18_ap_portal_form_csrf_and_html(void) {
    kuro_settings_t cfg;
    kuro_settings_set_defaults(&cfg);
    snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "OldNet");
    snprintf(cfg.wifi_pass, sizeof(cfg.wifi_pass), "test-only-value-b");

    kuro_ap_session_t sess;
    kuro_maint_init_session(&sess, 0x12345678U);
    assert(strncmp(sess.ssid, "KURO-", 5) == 0);
    assert(strlen(sess.pass) == 8);
    assert(strlen(sess.csrf) == 16);

    char html[4096];
    int hlen = kuro_maint_render_html(&cfg, &sess, html, sizeof(html));
    assert(hlen > 200);
    assert(strstr(html, sess.csrf) != NULL);
    assert(strstr(html, "test-only-value-b") == NULL); /* NEVER leak password in HTML */

    assert(strstr(html,"时钟设置") && strstr(html,"<details>"));
    strcpy(cfg.wifi_ssid,"A&B's");
    assert(kuro_maint_render_html(&cfg,&sess,html,sizeof(html))>0 && strstr(html,"A&amp;B&#39;s"));
    assert(kuro_maint_render_html(&cfg,&sess,html,24)<0);
    /* Wrong CSRF -> rejected */
    bool changed = false;
    assert(kuro_maint_apply_form_post(&cfg, &sess, "csrf=WRONGTKN&tz=480", &changed) == false);
    assert(cfg.tz_offset_min == 0);

    /* Valid CSRF, blank wifi_pass -> updates fields AND preserves existing wifi_pass */
    char body[512];
    snprintf(body, sizeof(body),
             "csrf=%s&tz=480&lat=30.0&lon=120.0&wifi_ssid=New+Home%%20AP&wifi_pass=&"
             "ntp=time.google.com&auto_sync=1&led_en=1&led_warn=18&led_crit=9&led_ms=150",
             sess.csrf);
    assert(kuro_maint_apply_form_post(&cfg, &sess, body, &changed) == true);
    assert(changed == true);
    assert(cfg.tz_offset_min == 480);
    assert(fabs(cfg.lat_deg - 30.0) < 0.001);
    assert(strcmp(cfg.wifi_ssid, "New Home AP") == 0);
    assert(strcmp(cfg.wifi_pass, "test-only-value-b") == 0); /* preserved! */
    assert(strcmp(cfg.ntp_server, "time.google.com") == 0);
    assert(cfg.led_warn_pct == 18 && cfg.led_crit_pct == 9 && cfg.led_blink_ms == 150);
    suite_ok("V3 AP portal HTML rendering, CSRF validation, URL decode & password preservation");
}

int main(void) {
    kuro_settings_t cfg;
    kuro_settings_set_defaults(&cfg);
    kuro_rtc_state_t st;
    for (int i=0; i<=100; ++i) {
        kuro_rtc_state_init_default(&st);
        kuro_battery_update_filter(&st,&cfg,true,i,4000);
        assert(st.filtered_bat_pct==i && st.display_bat_pct==((i+2)/5)*5);
    }
    kuro_rtc_state_init_default(&st);
    kuro_battery_update_filter(&st,&cfg,true,82,3982);
    kuro_battery_update_filter(&st,&cfg,true,84,3990);
    assert(st.filtered_bat_pct==83 && st.display_bat_pct==80);
    kuro_battery_update_filter(&st,&cfg,true,85,3998);
    assert(st.display_bat_pct==85);
    test_01_leap_and_calendar();
    test_02_year_progress();
    test_03_solar_and_polar();
    test_04_24_scenes_integrity_and_safe_zone();
    test_05_rtc_state_crc32();
    test_06_green_led_low_bat_state_machine();
    test_07_clock_partial_refresh_planner();
    test_08_zero_home_battery_display_invariant();
    test_09_partial_refresh_pixel_isolation();
    test_10_touch_policy();
    test_11_bounded_rtc_alarm_fault();
    test_12_settings_and_json_security();
    test_13_day_night_polarity();
    test_14_utc_to_local_conversion();
    test_15_rtc_fb_crc32_integrity();
    test_16_unified_wakeup_scheduler();
    test_17_sntp_sync_policy();
    test_18_ap_portal_form_csrf_and_html();
    printf("\n=== ALL %d/18 KURO V3 UNIT TEST SUITES PASSED (0 FAILURES) ===\n", g_passed);
    return 0;
}
