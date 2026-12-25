#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "board_hal.h"
#include "gfx_1bit.h"
#include "kuro_app.h"
#include "kuro_settings.h"
#include "power_manager.h"
#include "time_service.h"

/* ============================================================================
 * Mock HAL State for Full End-to-End Testing of kuro_app_run_cycle()
 * ============================================================================ */
typedef struct {
    kuro_wake_reason_t wake_reason;
    kuro_datetime_t rtc_utc;
    kuro_settings_t nvs_cfg;
    uint16_t bat_mv;
    uint8_t  bat_pct;
    bool     pwr_held;
    uint32_t pwr_hold_limit_ms;
    uint32_t elapsed_delay_ms;
    bool     epd_fail_full;
    bool     epd_fail_partial;
    bool     touch_tap_enabled;
    uint16_t touch_x;
    uint16_t touch_y;
    bool     ap_will_modify_cfg;
    int16_t  ap_new_tz_offset_min;
    bool fail_write;
    bool     sntp_succeed;
    kuro_datetime_t sntp_result_utc;

    /* Recorded observations */
    int power_init_calls;
    int epd_full_calls;
    int epd_partial_calls;
    int epd_sleep_calls;
    int touch_wake_calls;
    int touch_sleep_calls;
    int green_led_blink_calls;
    uint8_t last_led_blink_count;
    int nvs_save_calls;
    int sntp_calls;
    int rtc_write_calls;
    int ap_portal_calls;
    int deep_sleep_calls;
    uint32_t last_sleep_sec;
    bool last_sleep_use_rtc;
    int safe_shutdown_calls;
    bool last_shutdown_hard_off;
} mock_hal_t;

static mock_hal_t g_hal;

static void mock_reset(void) {
    memset(&g_hal, 0, sizeof(g_hal));
    kuro_settings_set_defaults(&g_hal.nvs_cfg);
    g_hal.nvs_cfg.tz_offset_min = 6 * 60; /* UTC rollover test fixture */
    g_hal.nvs_cfg.lon_deg = 90.0;
    g_hal.nvs_cfg.lat_deg = 35.0;
    g_hal.rtc_utc = (kuro_datetime_t){2026, 12, 9, 8, 28, 10, true}; /* 14:28:10 local */
    g_hal.bat_mv = 4050;
    g_hal.bat_pct = 85;
}

/* --- Mock HAL Implementations --- */
kuro_err_t kuro_hal_power_init_early(void) { g_hal.power_init_calls++; return KURO_OK; }
void kuro_hal_vbat_latch_set(bool on) { (void)on; }
void kuro_hal_audio_power_off(void) {}

bool kuro_hal_pwr_btn_is_pressed(void) {
    if (!g_hal.pwr_held) return false;
    return g_hal.elapsed_delay_ms < g_hal.pwr_hold_limit_ms;
}

bool kuro_hal_boot_btn_is_pressed(void) { return false; }

void kuro_hal_delay_ms(uint32_t ms) {
    g_hal.elapsed_delay_ms += ms;
}

kuro_wake_reason_t kuro_hal_get_wake_reason(void) { return g_hal.wake_reason; }

void kuro_hal_enter_deep_sleep(uint32_t fallback_timer_sec, bool use_rtc_ext1, bool keep_epd_power_rail) {
    (void)keep_epd_power_rail;
    g_hal.deep_sleep_calls++;
    g_hal.last_sleep_sec = fallback_timer_sec;
    g_hal.last_sleep_use_rtc = use_rtc_ext1;
}

void kuro_hal_safe_shutdown(bool rtc_keeps_time_on_hard_off) {
    g_hal.safe_shutdown_calls++;
    g_hal.last_shutdown_hard_off = rtc_keeps_time_on_hard_off;
}

bool kuro_hal_settings_init_and_load(kuro_settings_t *cfg) {
    *cfg = g_hal.nvs_cfg;
    return true;
}

bool kuro_hal_settings_save(const kuro_settings_t *cfg) {
    g_hal.nvs_cfg = *cfg;
    g_hal.nvs_save_calls++;
    return true;
}

void kuro_hal_green_led_off(void) {}
void kuro_hal_green_led_blink(uint8_t count, uint16_t pulse_ms) {
    (void)pulse_ms;
    g_hal.green_led_blink_calls++;
    g_hal.last_led_blink_count = count;
}

void kuro_hal_epd_set_prev_fb(const uint8_t prev_fb[5000]) { (void)prev_fb; }
kuro_err_t kuro_hal_epd_init_full(void) { return KURO_OK; }
kuro_err_t kuro_hal_epd_init_partial(void) { return KURO_OK; }

kuro_err_t kuro_hal_epd_refresh_full(const uint8_t fb[5000]) {
    (void)fb;
    g_hal.epd_full_calls++;
    return g_hal.epd_fail_full ? KURO_ERR_TIMEOUT : KURO_OK;
}

kuro_err_t kuro_hal_epd_refresh_partial_rect(const uint8_t fb[5000], int x, int y, int w, int h) {
    (void)fb; (void)x; (void)y; (void)w; (void)h;
    g_hal.epd_partial_calls++;
    return g_hal.epd_fail_partial ? KURO_ERR_TIMEOUT : KURO_OK;
}

kuro_err_t kuro_hal_epd_sleep(void) { g_hal.epd_sleep_calls++; return KURO_OK; }

kuro_err_t kuro_hal_rtc_read_utc(kuro_datetime_t *utc_out) {
    *utc_out = g_hal.rtc_utc;
    return KURO_OK;
}

kuro_err_t kuro_hal_rtc_write_utc(const kuro_datetime_t *utc_in) {
    if (g_hal.fail_write) return KURO_ERR_I2C;
    g_hal.rtc_utc = *utc_in;
    g_hal.rtc_write_calls++;
    return KURO_OK;
}

kuro_err_t kuro_hal_rtc_clear_alarm_and_check_int(bool *int_still_low_out) {
    *int_still_low_out = false;
    return KURO_OK;
}

kuro_err_t kuro_hal_rtc_set_alarm_after_sec(uint32_t seconds) {
    (void)seconds;
    return KURO_OK;
}

kuro_err_t kuro_hal_shtc3_read(int16_t *temp_c_x10, uint16_t *rh_x10) {
    *temp_c_x10 = 224;
    *rh_x10 = 480;
    return KURO_OK;
}

kuro_err_t kuro_hal_battery_read(uint16_t *mv_out, uint8_t *est_pct_out) {
    *mv_out = g_hal.bat_mv;
    *est_pct_out = g_hal.bat_pct;
    return KURO_OK;
}

kuro_err_t kuro_hal_touch_sleep(void) { g_hal.touch_sleep_calls++; return KURO_OK; }
kuro_err_t kuro_hal_touch_wake(void) { g_hal.touch_wake_calls++; return KURO_OK; }

bool kuro_hal_touch_poll(uint16_t *x, uint16_t *y) {
    if (g_hal.touch_tap_enabled) {
        *x = g_hal.touch_x;
        *y = g_hal.touch_y;
        g_hal.touch_tap_enabled = false; /* single tap */
        return true;
    }
    return false;
}

kuro_err_t kuro_hal_wifi_sntp_sync(const kuro_settings_t *cfg, kuro_datetime_t *utc_out) {
    (void)cfg;
    g_hal.sntp_calls++;
    if (g_hal.sntp_succeed) {
        *utc_out = g_hal.sntp_result_utc;
        return KURO_OK;
    }
    return KURO_ERR_WIFI;
}

kuro_err_t kuro_hal_run_ap_portal(kuro_settings_t *cfg, const char *ssid, const char *pass, bool *cfg_changed_out) {
    assert(strncmp(ssid, "KURO-", 5) == 0);
    assert(strlen(pass) == 8);
    g_hal.ap_portal_calls++;
    if (g_hal.ap_will_modify_cfg) {
        cfg->tz_offset_min = g_hal.ap_new_tz_offset_min;
        strcpy(cfg->wifi_ssid,"New network");
        kuro_hal_settings_save(cfg);
        *cfg_changed_out = true;
    } else {
        *cfg_changed_out = false;
    }
    return KURO_OK;
}

/* ============================================================================
 * 12 End-to-End Application Scenarios
 * ============================================================================ */
static int g_e2e_passed = 0;

static void e2e_ok(const char *name) {
    g_e2e_passed++;
    printf("[PASS] E2E %02d: %s\n", g_e2e_passed, name);
}

static void e2e_01_cold_boot_utc_to_local(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    memset(&rtc, 0, sizeof(rtc));
    memset(&fb, 0, sizeof(fb));

    /* 2026-12-09 18:30:10 UTC + UTC+6 => 2026-12-10 00:30:10 local! */
    g_hal.wake_reason = KURO_WAKE_COLD_BOOT;
    g_hal.rtc_utc = (kuro_datetime_t){2026, 12, 9, 18, 30, 10, true};

    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.power_init_calls == 1);
    assert(g_hal.epd_full_calls == 1 && g_hal.epd_partial_calls == 0);
    assert(g_hal.touch_wake_calls == 0); /* NEVER wake touch on cold boot */
    assert(g_hal.deep_sleep_calls == 1 && g_hal.last_sleep_sec == 50);
    assert(rtc.last_rendered_hour == 0 && rtc.last_rendered_minute == 30);
    assert(rtc.last_rendered_yday == kuro_day_of_year_0based(2026, 12, 10));
    assert(kuro_rtc_state_validate(&rtc) == true);
    assert(kuro_rtc_fb_verify(&rtc, fb.buf) == true);
    e2e_ok("Cold boot UTC->Local midnight rollover, full EPD refresh, FB CRC32 sealed");
}

static void e2e_02_rtc_wake_partial_and_no_touch(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    memset(&rtc, 0, sizeof(rtc));
    memset(&fb, 0, sizeof(fb));

    g_hal.wake_reason = KURO_WAKE_COLD_BOOT;
    g_hal.rtc_utc = (kuro_datetime_t){2026, 12, 9, 8, 28, 0, true}; /* 14:28 local */
    kuro_app_run_cycle(&rtc, &fb);

    /* Next minute RTC alarm wake -> MUST partial refresh & NEVER open touch */
    g_hal.epd_full_calls = 0; g_hal.epd_partial_calls = 0; g_hal.touch_wake_calls = 0;
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    g_hal.rtc_utc.minute = 29;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.epd_partial_calls == 1 && g_hal.epd_full_calls == 0);
    assert(g_hal.touch_wake_calls == 0);
    assert(rtc.last_rendered_minute == 29 && rtc.partial_refresh_count == 1);
    assert(kuro_rtc_fb_verify(&rtc, fb.buf) == true);
    e2e_ok("RTC alarm wake executes partial refresh & strictly blocks touch window");
}

static void e2e_03_corrupted_rtc_fb_forces_full_refresh(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    memset(&rtc, 0, sizeof(rtc));
    memset(&fb, 0, sizeof(fb));

    g_hal.wake_reason = KURO_WAKE_COLD_BOOT;
    kuro_app_run_cycle(&rtc, &fb);

    /* Corrupt 1 bit in retained RTC framebuffer before next minute wake */
    fb.buf[2500] ^= 0x80U;
    g_hal.epd_full_calls = 0; g_hal.epd_partial_calls = 0;
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    g_hal.rtc_utc.minute = 29;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.epd_full_calls == 1 && g_hal.epd_partial_calls == 0);
    assert(kuro_rtc_fb_verify(&rtc, fb.buf) == true);
    e2e_ok("1-bit RTC framebuffer corruption auto-detected & repaired via full refresh");
}

static void e2e_04_epd_failure_does_not_commit_state(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    memset(&rtc, 0, sizeof(rtc));
    memset(&fb, 0, sizeof(fb));

    /* First render succeeds at 14:28 */
    g_hal.wake_reason = KURO_WAKE_COLD_BOOT;
    kuro_app_run_cycle(&rtc, &fb);
    assert(rtc.last_rendered_minute == 28 && rtc.fb_valid == 1);

    /* Next wake at 14:29: both partial AND fallback full FAIL */
    g_hal.epd_fail_partial = true;
    g_hal.epd_fail_full = true;
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    g_hal.rtc_utc.minute = 29;
    kuro_app_run_cycle(&rtc, &fb);

    /* MUST NOT commit 29; fb_valid must be cleared; epd_fail_count incremented */
    assert(rtc.last_rendered_minute == 28);
    assert(rtc.fb_valid == 0);
    assert(rtc.epd_fail_count == 1);

    /* Recovery wake at 14:30: EPD healthy again -> forces FULL refresh & commits 30 */
    g_hal.epd_fail_partial = false;
    g_hal.epd_fail_full = false;
    g_hal.epd_full_calls = 0;
    g_hal.rtc_utc.minute = 30;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.epd_full_calls == 1);
    assert(rtc.last_rendered_minute == 30 && rtc.fb_valid == 1 && rtc.epd_fail_count == 0);
    e2e_ok("EPD refresh failure never commits rendered state & recovers cleanly");
}

static void e2e_05_partial_fail_fallback_to_full(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    memset(&rtc, 0, sizeof(rtc));
    memset(&fb, 0, sizeof(fb));

    g_hal.wake_reason = KURO_WAKE_COLD_BOOT;
    kuro_app_run_cycle(&rtc, &fb);

    g_hal.epd_full_calls = 0; g_hal.epd_partial_calls = 0;
    g_hal.epd_fail_partial = true;
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    g_hal.rtc_utc.minute = 29;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.epd_partial_calls == 1 && g_hal.epd_full_calls == 1);
    assert(rtc.partial_fail_count == 1 && rtc.last_rendered_minute == 29 && rtc.fb_valid == 1);
    e2e_ok("Partial EPD failure automatically falls back to full refresh & commits");
}

static void e2e_06_boot_btn_pages_and_touch_window(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    memset(&rtc, 0, sizeof(rtc));
    memset(&fb, 0, sizeof(fb));

    g_hal.wake_reason = KURO_WAKE_COLD_BOOT;
    kuro_app_run_cycle(&rtc, &fb);
    assert(rtc.current_page == KURO_PAGE_CLOCK);

    /* BOOT wake -> advances immediately to Calendar & skips touch */
    g_hal.touch_wake_calls = 0; g_hal.touch_sleep_calls = 0;
    g_hal.wake_reason = KURO_WAKE_BOOT_BTN;
    kuro_app_run_cycle(&rtc, &fb);

    assert(rtc.current_page == KURO_PAGE_CALENDAR);
    assert(!g_hal.touch_wake_calls && g_hal.touch_sleep_calls == 1);
    assert(!g_hal.elapsed_delay_ms);
    kuro_app_run_cycle(&rtc,&fb);
    assert(rtc.current_page == KURO_PAGE_YEAR_PROGRESS && !g_hal.elapsed_delay_ms);
    assert(!g_hal.touch_wake_calls);
    e2e_ok("BOOT wake advances page from deep sleep & leaves calendar without waiting");
}

static void e2e_07_pwr_short_vs_long_press_shutdown(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&rtc);
    rtc.current_page = KURO_PAGE_CALENDAR;
    kuro_rtc_state_seal(&rtc);

    /* PWR short press (held 200ms < 2000ms) -> returns to Clock Home */
    g_hal.wake_reason = KURO_WAKE_PWR_BTN;
    g_hal.pwr_held = true;
    g_hal.pwr_hold_limit_ms = 200;
    kuro_app_run_cycle(&rtc, &fb);

    assert(rtc.current_page == KURO_PAGE_CLOCK);
    assert(g_hal.safe_shutdown_calls == 0 && g_hal.deep_sleep_calls == 1);

    /* PWR long press (held 2500ms >= 2000ms) -> renders shutdown screen & safe shutdown */
    g_hal.elapsed_delay_ms = 0;
    g_hal.epd_full_calls = 0; g_hal.deep_sleep_calls = 0;
    g_hal.pwr_held = true;
    g_hal.pwr_hold_limit_ms = 2500;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.safe_shutdown_calls == 1);
    assert(g_hal.last_shutdown_hard_off == false); /* [PENDING_P0_VERIFY] safe default */
    assert(g_hal.epd_full_calls == 1);
    assert(g_hal.deep_sleep_calls == 0);
    e2e_ok("PWR short press returns Home; PWR long press (>=2s) executes safe shutdown");
}

static void e2e_08_page6_touch_ap_portal_and_nvs_save(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&rtc);
    rtc.current_page = KURO_PAGE_TEMP_HUMIDITY; /* BOOT wake will advance to Page 6 */
    kuro_rtc_state_seal(&rtc);

    g_hal.wake_reason = KURO_WAKE_BOOT_BTN;
    g_hal.touch_tap_enabled = true;
    g_hal.touch_x = 50;
    g_hal.touch_y = 168; /* inside START WI-FI AP button */
    g_hal.ap_will_modify_cfg = true;
    g_hal.ap_new_tz_offset_min = 480; /* UTC+8 */

    kuro_app_run_cycle(&rtc, &fb);

    assert(rtc.current_page == KURO_PAGE_BATTERY_MAINT);
    assert(g_hal.ap_portal_calls == 1);
    assert(g_hal.nvs_save_calls == 1);
    assert(g_hal.nvs_cfg.tz_offset_min == 480);
    assert(g_hal.epd_full_calls == 3); /* initial Page 6 + AP credentials + post-AP clean Page 6 */
    assert(g_hal.touch_wake_calls==1 && rtc.sync_requested && g_hal.last_sleep_sec==3);
    g_hal.wake_reason=KURO_WAKE_RTC_ALARM;
    g_hal.sntp_succeed=true;
    g_hal.sntp_result_utc=g_hal.rtc_utc;
    kuro_app_run_cycle(&rtc,&fb);
    assert(g_hal.sntp_calls==1 && g_hal.rtc_write_calls==1 && !rtc.sync_requested);
    int frames=g_hal.epd_full_calls;
    kuro_app_run_cycle(&rtc,&fb);
    assert(g_hal.sntp_calls==1 && g_hal.epd_full_calls==frames);
    e2e_ok("Page 6 touch launches AP portal, saves NVS on change & restores screen");
}

static void e2e_09_weekly_sntp_sync_and_low_bat_skip(void) {
    mock_reset();
    snprintf(g_hal.nvs_cfg.wifi_ssid, sizeof(g_hal.nvs_cfg.wifi_ssid), "fixture-network");
    g_hal.sntp_succeed = true;
    g_hal.sntp_result_utc = (kuro_datetime_t){2026, 12, 9, 9, 0, 0, true}; /* 15:00 local */

    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&rtc);
    kuro_rtc_state_seal(&rtc);

    /* Normal battery 85% -> SNTP runs, updates PCF85063 & last_sync_epoch */
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.sntp_calls == 1 && g_hal.rtc_write_calls == 1);
    assert(rtc.last_rendered_hour == 15 && rtc.last_rendered_minute == 0);
    assert(rtc.last_sync_epoch == kuro_datetime_to_epoch(&g_hal.sntp_result_utc));

    /* Low battery 15% + overdue sync -> MUST skip SNTP to preserve battery */
    g_hal.sntp_calls = 0;
    g_hal.bat_pct = 15; g_hal.bat_mv = 3650;
    rtc.last_sync_epoch -= 10LL * 86400LL;
    rtc.filtered_bat_pct = 15;
    kuro_rtc_state_seal(&rtc);
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.sntp_calls == 0);
    mock_reset();
    memset(&rtc,0,sizeof(rtc));
    strcpy(g_hal.nvs_cfg.wifi_ssid,"Test");
    g_hal.sntp_result_utc=g_hal.rtc_utc;
    g_hal.rtc_utc.valid=false;
    g_hal.sntp_succeed=true;
    kuro_app_run_cycle(&rtc,&fb);
    assert(g_hal.rtc_write_calls==1 && rtc.last_sync_epoch>0);
    e2e_ok("7-day automatic SNTP sync updates RTC & skips cleanly when battery < 20%");
}

static void e2e_10_sntp_failure_bounded_retry_offline_safe(void) {
    mock_reset();
    snprintf(g_hal.nvs_cfg.wifi_ssid, sizeof(g_hal.nvs_cfg.wifi_ssid), "fixture-network");
    g_hal.sntp_succeed = false;

    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&rtc);
    kuro_rtc_state_seal(&rtc);

    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.sntp_calls == 1);
    assert(rtc.sync_retry_pending == 1U);
    assert(g_hal.epd_full_calls == 1); /* Offline clock still rendered normally */
    assert(g_hal.deep_sleep_calls == 1);
    e2e_ok("Failed SNTP sets bounded single next-day retry without blocking offline UI");
}

static void e2e_11_green_led_alerts_and_critical_shutdown(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&rtc);
    kuro_rtc_state_seal(&rtc);

    /* Two consecutive samples at 15% -> 1 blink */
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    g_hal.bat_pct = 15; g_hal.bat_mv = 3660;
    kuro_app_run_cycle(&rtc, &fb);
    assert(g_hal.green_led_blink_calls == 0); /* 1st sample */

    g_hal.rtc_utc.minute++;
    kuro_app_run_cycle(&rtc, &fb);
    assert(g_hal.green_led_blink_calls == 1 && g_hal.last_led_blink_count == 1);

    /* Critical battery 3340mV -> immediate safe shutdown */
    g_hal.safe_shutdown_calls = 0; g_hal.deep_sleep_calls = 0;
    g_hal.bat_pct = 2; g_hal.bat_mv = 3340;
    kuro_app_run_cycle(&rtc, &fb);
    assert(g_hal.safe_shutdown_calls == 1 && g_hal.deep_sleep_calls == 0);
    e2e_ok("Green LED 1-blink alert & critical battery safe shutdown in full app cycle");
}

static void e2e_12_unified_scheduler_non_clock_page(void) {
    mock_reset();
    kuro_rtc_state_t rtc;
    kuro_fb_t fb;
    kuro_rtc_state_init_default(&rtc);
    rtc.current_page = KURO_PAGE_CALENDAR;
    kuro_rtc_state_seal(&rtc);

    /* 14:28 local -> ~9.5h until midnight -> capped to 6h (21600s) battery safety check */
    g_hal.wake_reason = KURO_WAKE_RTC_ALARM;
    kuro_app_run_cycle(&rtc, &fb);

    assert(g_hal.deep_sleep_calls == 1);
    assert(g_hal.last_sleep_sec == KURO_BAT_CHECK_MAX_SEC);
    e2e_ok("Calendar page suppresses 1-min wakeups & enforces 6h battery check cap");
}

static void e2e_13_manual_sync(void) {
    enum { SUCCESS, NO_NETWORK, LOW, OFFLINE, RTC_ERROR, GAP, OUTSIDE };
    for (int mode=SUCCESS;mode<=OUTSIDE;mode++) {
        mock_reset();
        kuro_rtc_state_t rtc;
        kuro_fb_t fb={0};
        kuro_rtc_state_init_default(&rtc);
        rtc.current_page=KURO_PAGE_TEMP_HUMIDITY;
        int64_t previous=kuro_datetime_to_epoch(&g_hal.rtc_utc)-3600;
        rtc.last_sync_epoch=previous;
        kuro_rtc_state_seal(&rtc);
        if(mode!=NO_NETWORK) strcpy(g_hal.nvs_cfg.wifi_ssid,"Saved");
        if(mode==LOW) g_hal.bat_pct=19;
        g_hal.wake_reason=KURO_WAKE_BOOT_BTN;
        g_hal.touch_tap_enabled=true;
        g_hal.touch_x=mode==GAP ? 100 : 146;
        g_hal.touch_y=mode==OUTSIDE ? 180 : 162;
        g_hal.sntp_succeed=mode!=OFFLINE;
        g_hal.fail_write=mode==RTC_ERROR;
        g_hal.sntp_result_utc=g_hal.rtc_utc;
        g_hal.sntp_result_utc.minute++;
        kuro_app_run_cycle(&rtc,&fb);
        assert(rtc.current_page==KURO_PAGE_BATTERY_MAINT);
        assert(!g_hal.ap_portal_calls && !g_hal.nvs_save_calls);
        assert(g_hal.sntp_calls==(mode==SUCCESS || mode==OFFLINE || mode==RTC_ERROR));
        assert(g_hal.rtc_write_calls==(mode==SUCCESS));
        assert(rtc.last_sync_epoch==(mode==SUCCESS ? kuro_datetime_to_epoch(&g_hal.sntp_result_utc) : previous));
        assert(g_hal.deep_sleep_calls==1 && kuro_rtc_state_validate(&rtc));
    }
    e2e_ok("Manual sync bypasses weekly interval, handles failure and ignores gap/outside taps");
}

int main(void) {
    e2e_01_cold_boot_utc_to_local();
    e2e_02_rtc_wake_partial_and_no_touch();
    e2e_03_corrupted_rtc_fb_forces_full_refresh();
    e2e_04_epd_failure_does_not_commit_state();
    e2e_05_partial_fail_fallback_to_full();
    e2e_06_boot_btn_pages_and_touch_window();
    e2e_07_pwr_short_vs_long_press_shutdown();
    e2e_08_page6_touch_ap_portal_and_nvs_save();
    e2e_09_weekly_sntp_sync_and_low_bat_skip();
    e2e_10_sntp_failure_bounded_retry_offline_safe();
    e2e_11_green_led_alerts_and_critical_shutdown();
    e2e_12_unified_scheduler_non_clock_page();
    e2e_13_manual_sync();
    printf("\n=== ALL %d/13 KURO V3 FULL-APP MOCK-HAL E2E SCENARIOS PASSED (0 FAILURES) ===\n", g_e2e_passed);
    return 0;
}
