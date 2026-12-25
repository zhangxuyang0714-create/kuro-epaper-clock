#include "kuro_app.h"
#include <stdio.h>
#include <string.h>
#include "board_hal.h"
#include "kuro_maint.h"
#include "kuro_settings.h"
#include "kuro_ui.h"
#include "time_service.h"

static void format_last_sync_label(int64_t last_sync_epoch, int tz_offset_min,
                                   char *out, size_t out_len) {
    if (last_sync_epoch <= 0) {
        snprintf(out, out_len, "--");
        return;
    }
    kuro_datetime_t sync_utc;
    kuro_datetime_t sync_local;
    kuro_epoch_to_datetime(last_sync_epoch, &sync_utc);
    kuro_utc_to_local(&sync_utc, tz_offset_min, &sync_local);
    snprintf(out, out_len, "%02d/%02d %02d:%02d", sync_local.month, sync_local.day,
             sync_local.hour, sync_local.minute);
}

static void populate_ui_model(kuro_ui_model_t *model,
                              const kuro_datetime_t *local_dt,
                              const kuro_settings_t *cfg,
                              const kuro_rtc_state_t *rtc_state) {
    memset(model, 0, sizeof(*model));
    model->now = *local_dt;
    model->lat_deg = cfg->lat_deg;
    model->lon_deg = cfg->lon_deg;
    model->tz_offset_min = cfg->tz_offset_min;
    model->bat_valid = (rtc_state->last_bat_valid != 0U);
    model->bat_pct = rtc_state->display_bat_pct;
    model->bat_mv = rtc_state->last_bat_mv;
    model->led_alert_enabled = (cfg->led_alert_enabled != 0U);
    model->led_warn_pct = cfg->led_warn_pct;
    model->led_crit_pct = cfg->led_crit_pct;
    model->led_blink_ms = cfg->led_blink_ms;
    model->fw_version = KURO_FW_VERSION_STR;
    format_last_sync_label(rtc_state->last_sync_epoch, cfg->tz_offset_min,
                           model->last_sync_label, sizeof(model->last_sync_label));
    model->sync_status = !cfg->wifi_ssid[0] ? SYNC_SETUP :
        !cfg->auto_sync_enabled ? SYNC_DISABLED :
        rtc_state->sync_requested ? (rtc_state->last_bat_valid && rtc_state->filtered_bat_pct < 20 ? SYNC_LOW : SYNC_PENDING) :
        rtc_state->sync_retry_pending ? SYNC_RETRY :
        rtc_state->last_sync_attempt_epoch > rtc_state->last_sync_epoch ? SYNC_FAILED : SYNC_LAST;
}

static kuro_err_t epd_push_full(const kuro_fb_t *fb) {
    kuro_err_t err = kuro_hal_epd_init_full();
    if (err == KURO_OK) {
        err = kuro_hal_epd_refresh_full(fb->buf);
    }
    return err;
}

static void show_maintenance(kuro_fb_t *work, kuro_fb_t *last, kuro_rtc_state_t *state,
                             const kuro_ui_model_t *model) {
    kuro_ui_render_page(work, KURO_PAGE_BATTERY_MAINT, model);
    if (epd_push_full(work) == KURO_OK) {
        *last = *work;
        kuro_rtc_fb_seal(state, last->buf);
    } else {
        state->fb_valid = 0;
    }
    kuro_hal_epd_sleep();
}

/* Manual failures leave the existing automatic schedule untouched. */
static bool sync_clock(const kuro_settings_t *cfg, kuro_rtc_state_t *state,
                       kuro_datetime_t *utc) {
    kuro_datetime_t fresh = {0};
    if (kuro_hal_wifi_sntp_sync(cfg, &fresh) != KURO_OK || !fresh.valid ||
        kuro_hal_rtc_write_utc(&fresh) != KURO_OK) return false;
    *utc = fresh;
    state->last_sync_epoch = kuro_datetime_to_epoch(utc);
    state->last_sync_attempt_epoch = state->last_sync_epoch;
    state->sync_retry_pending = 0;
    state->sync_requested = 0;
    return true;
}

static bool hit_action(uint16_t x, uint16_t y, int left) {
    return x >= left && x < left + KURO_ACTION_W &&
           y >= KURO_ACTION_Y && y < KURO_ACTION_Y + KURO_ACTION_H;
}

static bool check_pwr_long_press(void) {
    if (!kuro_hal_pwr_btn_is_pressed()) {
        return false;
    }
    uint32_t held_ms = 0U;
    while (held_ms < KURO_PWR_LONG_PRESS_MS) {
        kuro_hal_delay_ms(KURO_PWR_POLL_STEP_MS);
        held_ms += KURO_PWR_POLL_STEP_MS;
        if (!kuro_hal_pwr_btn_is_pressed()) {
            return false;
        }
    }
    return true;
}

static void perform_safe_shutdown(kuro_rtc_state_t *rtc_state, kuro_fb_t *last_fb,
                                  bool low_battery_shutdown) {
    kuro_fb_t shutdown_fb;
    kuro_ui_render_shutdown(&shutdown_fb, low_battery_shutdown);
    if (epd_push_full(&shutdown_fb) == KURO_OK) {
        *last_fb = shutdown_fb;
        kuro_rtc_fb_seal(rtc_state, last_fb->buf);
    } else {
        rtc_state->fb_valid = 0U;
    }
    kuro_hal_epd_sleep();
    kuro_hal_green_led_off();
    kuro_hal_touch_sleep();
    rtc_state->last_rendered_scene_idx = -1;
    kuro_rtc_state_seal(rtc_state);
    /* [PENDING_P0_VERIFY]: default rtc_keeps_time_on_hard_off=false -> safe time-keeping sleep
     * until P0 hardware audit verifies whether VBAT hard-off preserves PCF85063 RTC time.
     */
    kuro_hal_safe_shutdown(false);
}

void kuro_app_run_cycle(kuro_rtc_state_t *rtc_state, kuro_fb_t *last_fb) {
    if (!rtc_state || !last_fb) {
        return;
    }

    /* 1. Glitch-free VBAT latch + keep Audio/Green LED/Touch OFF */
    kuro_hal_power_init_early();
    kuro_hal_touch_sleep();

    kuro_wake_reason_t wake = kuro_hal_get_wake_reason();

    /* 2. Validate RTC retained state (magic + schema_ver=4 + CRC32); auto-recover if invalid */
    bool cold_or_corrupt = !kuro_rtc_state_validate(rtc_state);
    if (cold_or_corrupt) {
        kuro_rtc_state_init_default(rtc_state);
    }

    /* 3. Initialize NVS (without erasing saved settings) and load low-frequency user settings */
    kuro_settings_t cfg;
    if (!kuro_hal_settings_init_and_load(&cfg)) {
        kuro_settings_set_defaults(&cfg);
    }

    /* 4. Clear PCF85063 alarm flag and detect stuck INT pin (bounded recovery) */
    bool int_still_low = false;
    if (kuro_hal_rtc_clear_alarm_and_check_int(&int_still_low) == KURO_OK) {
        kuro_record_rtc_alarm_fault(rtc_state, int_still_low);
    }

    /* 5. Physical button handling:
     *    - PWR long-press (>=2000ms): display static sleeping-cat screen & safe shutdown
     *    - PWR short-press: return to Clock Home
     *    - BOOT short-press: advance to next page immediately from deep sleep
     */
    bool page_changed = false;
    if (wake == KURO_WAKE_PWR_BTN) {
        if (check_pwr_long_press()) {
            perform_safe_shutdown(rtc_state, last_fb, false);
            return;
        }
        if (rtc_state->current_page != (uint8_t)KURO_PAGE_CLOCK) {
            rtc_state->current_page = (uint8_t)KURO_PAGE_CLOCK;
            page_changed = true;
        }
    } else if (wake == KURO_WAKE_BOOT_BTN) {
        rtc_state->current_page = (uint8_t)((rtc_state->current_page + 1U) % KURO_PAGE_COUNT);
        page_changed = true;
    }

    /* 6. Read UTC from PCF85063 and convert to local timezone (pure C99) */
    kuro_datetime_t utc = {2026, 12, 9, 5, 28, 0, false};
    if (kuro_hal_rtc_read_utc(&utc) != KURO_OK) {
        utc.valid = false;
    }
    int64_t now_utc_epoch = kuro_datetime_to_epoch(&utc);
    kuro_datetime_t local;
    kuro_utc_to_local(&utc, cfg.tz_offset_min, &local);

    /* 7. Read battery ADC & update filter; preserve underlying critical-battery safe shutdown */
    uint16_t bat_mv = 0U;
    uint8_t bat_pct = 0U;
    bool bat_ok = (kuro_hal_battery_read(&bat_mv, &bat_pct) == KURO_OK);
    kuro_battery_update_filter(rtc_state, &cfg, bat_ok, bat_pct, bat_mv);

    if (kuro_is_safe_shutdown_battery(rtc_state)) {
        perform_safe_shutdown(rtc_state, last_fb, true);
        return;
    }

    /* A stopped external RTC must not prevent the first network sync. */
    if (cold_or_corrupt && !utc.valid && cfg.wifi_ssid[0]) rtc_state->sync_requested = 1;
    /* 8. Weekly automatic Wi-Fi STA + SNTP sync (7-day cadence; skipped if battery < 20%;
     *    bounded single next-day retry; silent failure never blocks offline operation).
     */
    bool force_full = cold_or_corrupt || page_changed;
    if (wake != KURO_WAKE_PWR_BTN && wake != KURO_WAKE_BOOT_BTN &&
        kuro_sync_should_run(rtc_state, &cfg, now_utc_epoch)) {
        if (sync_clock(&cfg, rtc_state, &utc)) {
            now_utc_epoch = kuro_datetime_to_epoch(&utc);
            kuro_utc_to_local(&utc, cfg.tz_offset_min, &local);
            force_full = true;
        } else {
            rtc_state->last_sync_attempt_epoch = now_utc_epoch;
            rtc_state->sync_requested = 0;
            rtc_state->sync_retry_pending = utc.valid && cfg.retry_next_day && !rtc_state->sync_retry_pending;
        }
    }

    /* 9. Onboard Green LED (GPIO3) low-battery reminder piggybacking on existing wakeup */
    kuro_led_alert_mode_t led_mode = kuro_calc_green_led_alert(rtc_state, &cfg);
    if (led_mode == KURO_LED_ALERT_WARN_1BLINK) {
        kuro_hal_green_led_blink(1U, cfg.led_blink_ms);
    } else if (led_mode == KURO_LED_ALERT_CRIT_2BLINK) {
        kuro_hal_green_led_blink(2U, cfg.led_blink_ms);
    } else {
        kuro_hal_green_led_off();
    }

    /* 10. Build UI model (zero home battery icon; Page 6 shows battery & LED config) */
    kuro_ui_model_t model;
    populate_ui_model(&model, &local, &cfg, rtc_state);

    if (rtc_state->current_page == (uint8_t)KURO_PAGE_TEMP_HUMIDITY) {
        int16_t t = 0;
        uint16_t rh = 0U;
        if (kuro_hal_shtc3_read(&t, &rh) == KURO_OK) {
            int32_t t_cal = (int32_t)t + (int32_t)cfg.temp_offset_x10;
            int32_t rh_cal = (int32_t)rh + (int32_t)cfg.rh_offset_x10;
            if (rh_cal < 0) rh_cal = 0;
            if (rh_cal > 1000) rh_cal = 1000;
            rtc_state->last_temp_c_x10 = (int16_t)t_cal;
            rtc_state->last_rh_x10 = (uint16_t)rh_cal;
            model.env_valid = true;
        }
        model.temp_c_x10 = rtc_state->last_temp_c_x10;
        model.rh_x10 = rtc_state->last_rh_x10;
    }

    /* 11. Render & refresh EPD — ONLY commit rendered state & RTC FB CRC32 on verified KURO_OK */
    kuro_solar_t sol = {0};
    if (rtc_state->current_page == KURO_PAGE_CLOCK)
        sol = kuro_calc_solar(local.year, local.month, local.day,
                              cfg.lat_deg, cfg.lon_deg, cfg.tz_offset_min);
    kuro_fb_t work_fb;

    if (rtc_state->current_page == (uint8_t)KURO_PAGE_CLOCK) {
        kuro_season_state_t sst = kuro_calc_season_state(local.year, local.month, local.day);
        bool is_night = kuro_is_night_time(&local, &sol);
        int sc_idx = kuro_scene_index(sst.season, (uint8_t)sst.stage, is_night);
        int yday = kuro_day_of_year_0based(local.year, local.month, local.day);
        bool fb_integrity_ok = kuro_rtc_fb_verify(rtc_state, last_fb->buf);

        kuro_refresh_mode_t rmode = kuro_plan_clock_refresh(
            rtc_state, fb_integrity_ok, sc_idx, is_night, yday,
            local.hour, local.minute, cfg.full_refresh_every, force_full);

        bool epd_committed = false;
        if (rmode == KURO_REFRESH_FULL) {
            kuro_ui_render_page(&work_fb, KURO_PAGE_CLOCK, &model);
            if (epd_push_full(&work_fb) == KURO_OK) {
                *last_fb = work_fb;
                kuro_rtc_fb_seal(rtc_state, last_fb->buf);
                rtc_state->partial_refresh_count = 0U;
                rtc_state->partial_fail_count = 0U;
                rtc_state->epd_fail_count = 0U;
                epd_committed = true;
            } else {
                if (rtc_state->epd_fail_count < 255U) rtc_state->epd_fail_count++;
                rtc_state->fb_valid = 0U;
            }
        } else if (rmode == KURO_REFRESH_PARTIAL_TIME ||
                   rmode == KURO_REFRESH_PARTIAL_TIME_DATE) {
            work_fb = *last_fb;
            kuro_ui_render_clock_time_only(&work_fb, &model, is_night);
            int rect_h = 36;
            if (rmode == KURO_REFRESH_PARTIAL_TIME_DATE) {
                kuro_ui_render_clock_date_only(&work_fb, &model, is_night);
                rect_h = KURO_TEXT_SAFE_H;
            }
            kuro_hal_epd_set_prev_fb(last_fb->buf);
            kuro_err_t perr = kuro_hal_epd_init_partial();
            if (perr == KURO_OK) {
                perr = kuro_hal_epd_refresh_partial_rect(
                    work_fb.buf, KURO_TEXT_SAFE_X0, KURO_TEXT_SAFE_Y0,
                    KURO_TEXT_SAFE_W, rect_h);
            }
            if (perr == KURO_OK) {
                *last_fb = work_fb;
                kuro_rtc_fb_seal(rtc_state, last_fb->buf);
                if (rtc_state->partial_refresh_count < 255U) rtc_state->partial_refresh_count++;
                rtc_state->partial_fail_count = 0U;
                rtc_state->epd_fail_count = 0U;
                epd_committed = true;
            } else {
                /* Bounded recovery: fallback to full physical refresh on partial failure */
                if (rtc_state->partial_fail_count < 255U) rtc_state->partial_fail_count++;
                kuro_ui_render_page(&work_fb, KURO_PAGE_CLOCK, &model);
                if (epd_push_full(&work_fb) == KURO_OK) {
                    *last_fb = work_fb;
                    kuro_rtc_fb_seal(rtc_state, last_fb->buf);
                    rtc_state->partial_refresh_count = 0U;
                    rtc_state->epd_fail_count = 0U;
                    epd_committed = true;
                } else {
                    if (rtc_state->epd_fail_count < 255U) rtc_state->epd_fail_count++;
                    rtc_state->fb_valid = 0U;
                }
            }
        }

        if (epd_committed) {
            rtc_state->last_rendered_scene_idx = (int16_t)sc_idx;
            rtc_state->last_rendered_is_night = is_night ? 1U : 0U;
            rtc_state->last_rendered_yday = yday;
            rtc_state->last_rendered_hour = (int8_t)local.hour;
            rtc_state->last_rendered_minute = (int8_t)local.minute;
        }
    } else {
        kuro_ui_render_page(&work_fb, (kuro_page_t)rtc_state->current_page, &model);
        bool unchanged = !force_full && kuro_rtc_fb_verify(rtc_state, last_fb->buf) &&
                         !memcmp(work_fb.buf, last_fb->buf, sizeof(work_fb.buf));
        if (!unchanged && epd_push_full(&work_fb) == KURO_OK) {
            *last_fb = work_fb;
            kuro_rtc_fb_seal(rtc_state, last_fb->buf);
            rtc_state->partial_refresh_count = 0U;
            rtc_state->epd_fail_count = 0U;
            rtc_state->last_rendered_scene_idx = -1; /* Force full restore on return to Clock */
        } else if (!unchanged) {
            if (rtc_state->epd_fail_count < 255U) rtc_state->epd_fail_count++;
            rtc_state->fb_valid = 0U;
        }
    }
    kuro_hal_epd_sleep();

    /* 12. Touch interaction window ONLY on physical button wakeup (never on RTC/timer wakeup).
     *     Pages 1-5 have no touch button: skip the 8s dead wait so BOOT/PWR stay responsive.
     *     Page 6 keeps the 8s touch window while polling BOOT/PWR for immediate early exit. */
    if (kuro_should_enable_touch_window(wake, (kuro_page_t)rtc_state->current_page)) {
        if (kuro_hal_touch_wake() == KURO_OK) {
            uint32_t window_ms = KURO_TOUCH_WINDOW_MS;
            bool btn_armed = (!kuro_hal_boot_btn_is_pressed() && !kuro_hal_pwr_btn_is_pressed());
            uint32_t elapsed_ms = 0U;
            while (elapsed_ms < window_ms) {
                bool any_btn = (kuro_hal_boot_btn_is_pressed() || kuro_hal_pwr_btn_is_pressed());
                if (!btn_armed) {
                    if (!any_btn) btn_armed = true;
                } else if (any_btn) {
                    break;
                }
                uint16_t tx = 0U;
                uint16_t ty = 0U;
                if (kuro_hal_touch_poll(&tx, &ty)) {
                    if (hit_action(tx, ty, KURO_SYNC_X)) {
                        kuro_hal_touch_sleep();
                        if (!cfg.wifi_ssid[0]) model.sync_status = SYNC_SETUP;
                        else if (!bat_ok) model.sync_status = SYNC_ADC_ERROR;
                        else if (rtc_state->filtered_bat_pct < 20) model.sync_status = SYNC_LOW;
                        else {
                            model.sync_status = SYNC_ACTIVE;
                            show_maintenance(&work_fb, last_fb, rtc_state, &model);
                            if (sync_clock(&cfg, rtc_state, &utc)) {
                                now_utc_epoch = kuro_datetime_to_epoch(&utc);
                                kuro_utc_to_local(&utc, cfg.tz_offset_min, &local);
                                populate_ui_model(&model, &local, &cfg, rtc_state);
                                model.sync_status = SYNC_OK;
                            } else model.sync_status = SYNC_FAILED;
                        }
                        show_maintenance(&work_fb, last_fb, rtc_state, &model);
                        break;
                    }
                    if (hit_action(tx, ty, KURO_AP_X)) {
                        /* Sleep touch while AP portal runs */
                        kuro_hal_touch_sleep();

                        kuro_ap_session_t sess;
                        uint32_t seed = (uint32_t)(now_utc_epoch & 0xFFFFFFFFLL) ^
                                        ((uint32_t)bat_mv << 16) ^ 0xA55A3C19U;
                        kuro_maint_init_session(&sess, seed);

                        model.ap_active = true;
                        snprintf(model.ap_ssid, sizeof(model.ap_ssid), "%s", sess.ssid);
                        snprintf(model.ap_pass, sizeof(model.ap_pass), "%s", sess.pass);
                        show_maintenance(&work_fb, last_fb, rtc_state, &model);

                        const kuro_settings_t before = cfg;
                        bool cfg_changed = false;
                        kuro_hal_run_ap_portal(&cfg, sess.ssid, sess.pass, &cfg_changed);
                        if (cfg_changed) {
                            /* The portal commits NVS before acknowledging the save. */
                            if (!utc.valid || strcmp(before.wifi_ssid, cfg.wifi_ssid) ||
                                strcmp(before.wifi_pass, cfg.wifi_pass) ||
                                strcmp(before.ntp_server, cfg.ntp_server)) {
                                rtc_state->sync_requested = cfg.wifi_ssid[0] != 0;
                                rtc_state->sync_retry_pending = 0;
                            }
                            kuro_utc_to_local(&utc, cfg.tz_offset_min, &local);
                        }

                        /* Exit AP: clear credentials from screen & restore normal Page 6 */
                        populate_ui_model(&model, &local, &cfg, rtc_state);
                        model.ap_active = false;
                        show_maintenance(&work_fb, last_fb, rtc_state, &model);
                        break;
                    }
                }
                kuro_hal_delay_ms(KURO_TOUCH_POLL_STEP_MS);
                elapsed_ms += KURO_TOUCH_POLL_STEP_MS;
            }
        }
        kuro_hal_touch_sleep();
    }

    /* 13. Unified wakeup scheduler: page tick, midnight, solar transition, SNTP sync, battery check */
    if (rtc_state->current_page == KURO_PAGE_BATTERY_MAINT) {
        kuro_datetime_t fresh;
        if (kuro_hal_rtc_read_utc(&fresh) == KURO_OK && fresh.valid) {
            now_utc_epoch = kuro_datetime_to_epoch(&fresh);
            kuro_utc_to_local(&fresh, cfg.tz_offset_min, &local);
        }
    }
    int sec_mid = kuro_seconds_until_midnight(&local);
    uint32_t sec_solar = rtc_state->current_page == KURO_PAGE_CLOCK ?
        kuro_seconds_until_next_solar_transition(&local, &sol) : 0;
    uint32_t sec_sync = kuro_seconds_until_next_sync(rtc_state, &cfg, now_utc_epoch);
    kuro_wake_plan_t plan = kuro_schedule_next_wake(
        (kuro_page_t)rtc_state->current_page, local.second, sec_mid, sec_solar, sec_sync);

    bool use_rtc_ext1 = (rtc_state->rtc_fallback_timer == 0U);
    if (use_rtc_ext1) {
        if (kuro_hal_rtc_set_alarm_after_sec(plan.wake_seconds) != KURO_OK) {
            use_rtc_ext1 = false;
        }
    }

    kuro_rtc_state_seal(rtc_state);
    /* Cut EPD3V3 rail during deep sleep (0uA EPD standby); kuro_hal_epd_init_partial()
     * reloads 0x26 base SRAM from RTC_SLOW_MEM last_fb->buf (~4ms at 10MHz SPI) so
     * minute ticks stay flicker-free without keeping EPD3V3 powered. */
    kuro_hal_enter_deep_sleep(plan.wake_seconds, use_rtc_ext1, false);
}
