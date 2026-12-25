#include "power_manager.h"
#include <stddef.h>
#include <string.h>

uint32_t kuro_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

void kuro_rtc_state_init_default(kuro_rtc_state_t *st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->magic = KURO_RTC_STATE_MAGIC;
    st->schema_ver = KURO_RTC_STATE_VER;
    st->length = (uint16_t)sizeof(*st);
    st->current_page = (uint8_t)KURO_PAGE_CLOCK;
    st->last_rendered_scene_idx = -1;
    st->last_rendered_yday = -1;
    st->last_rendered_hour = -1;
    st->last_rendered_minute = -1;
    st->fb_valid = 0;
    st->fb_crc32 = 0;
    kuro_rtc_state_seal(st);
}

void kuro_rtc_state_seal(kuro_rtc_state_t *st) {
    if (!st) return;
    st->magic = KURO_RTC_STATE_MAGIC;
    st->schema_ver = KURO_RTC_STATE_VER;
    st->length = (uint16_t)sizeof(*st);
    st->crc32 = kuro_crc32((const uint8_t *)st, (uint32_t)offsetof(kuro_rtc_state_t, crc32));
}

bool kuro_rtc_state_validate(const kuro_rtc_state_t *st) {
    if (!st) return false;
    if (st->magic != KURO_RTC_STATE_MAGIC) return false;
    if (st->schema_ver != KURO_RTC_STATE_VER) return false;
    if (st->length != (uint16_t)sizeof(*st)) return false;
    if (st->current_page >= KURO_PAGE_COUNT) return false;
    uint32_t expected = kuro_crc32((const uint8_t *)st, (uint32_t)offsetof(kuro_rtc_state_t, crc32));
    return expected == st->crc32;
}

void kuro_rtc_fb_seal(kuro_rtc_state_t *st, const uint8_t fb[5000]) {
    if (!st || !fb) return;
    st->fb_crc32 = kuro_crc32(fb, 5000U);
    st->fb_valid = 1;
}

bool kuro_rtc_fb_verify(const kuro_rtc_state_t *st, const uint8_t fb[5000]) {
    if (!st || !fb || !st->fb_valid) return false;
    return kuro_crc32(fb, 5000U) == st->fb_crc32;
}

void kuro_battery_update_filter(kuro_rtc_state_t *st, const kuro_settings_t *cfg,
                                bool valid, uint8_t pct, uint16_t mv) {
    if (!st || !cfg) return;
    if (!valid) {
        st->last_bat_valid = 0;
        return;
    }
    if (pct > 100) pct = 100;

    if (!st->last_bat_valid) {
        st->filtered_bat_pct = pct;
    } else {
        st->filtered_bat_pct = (uint8_t)((st->filtered_bat_pct + pct) / 2U);
    }
    /* UI only. Round to a 5-point step, hold the previous step at a noisy
     * boundary (e.g. 82/83). Safety and sync still use the finer estimate. */
    int fine = st->filtered_bat_pct;
    int delta = fine - st->display_bat_pct;
    if (!st->last_bat_valid || delta >= 4 || delta <= -4 || fine < 5 || fine >= 98) {
        st->display_bat_pct = (uint8_t)(((fine + 2) / 5) * 5);
    }
    st->last_bat_valid = 1;
    st->last_bat_pct = pct;
    st->last_bat_mv = mv;

    if (st->filtered_bat_pct < cfg->led_warn_pct) {
        if (st->warn_consecutive < 255) st->warn_consecutive++;
    } else {
        st->warn_consecutive = 0;
    }

    if (st->filtered_bat_pct < cfg->led_crit_pct) {
        if (st->crit_consecutive < 255) st->crit_consecutive++;
    } else {
        st->crit_consecutive = 0;
    }
}

kuro_led_alert_mode_t kuro_calc_green_led_alert(const kuro_rtc_state_t *st, const kuro_settings_t *cfg) {
    if (!st || !cfg) return KURO_LED_ALERT_OFF;
    if (!cfg->led_alert_enabled || !st->last_bat_valid) return KURO_LED_ALERT_OFF;
    if (st->filtered_bat_pct < cfg->led_crit_pct && st->crit_consecutive >= 2) {
        return KURO_LED_ALERT_CRIT_2BLINK;
    }
    if (st->filtered_bat_pct < cfg->led_warn_pct && st->warn_consecutive >= 2) {
        return KURO_LED_ALERT_WARN_1BLINK;
    }
    return KURO_LED_ALERT_OFF;
}

bool kuro_is_safe_shutdown_battery(const kuro_rtc_state_t *st) {
    if (!st || !st->last_bat_valid) return false;
    return (st->last_bat_mv > 0 && st->last_bat_mv <= KURO_SHUTDOWN_BAT_MV) ||
           (st->filtered_bat_pct <= KURO_SHUTDOWN_BAT_PCT && st->crit_consecutive >= 2);
}

/* Use a single due date for the scheduler and the actual STA attempt.
 * After a failed retry use the last attempt, not the overdue last success. */
static int64_t sync_target(const kuro_rtc_state_t *st, const kuro_settings_t *cfg) {
    if (!st || !cfg || !cfg->auto_sync_enabled || !cfg->wifi_ssid[0] ||
        (st->last_bat_valid && st->filtered_bat_pct < 20)) return -1;
    if (st->sync_requested) return 0;
    if (st->sync_retry_pending && cfg->retry_next_day)
        return st->last_sync_attempt_epoch + 86400LL;
    const int64_t base = st->last_sync_attempt_epoch > st->last_sync_epoch ?
                         st->last_sync_attempt_epoch : st->last_sync_epoch;
    return base > 0 ? base + (int64_t)cfg->sync_interval_days * 86400LL : 0;
}

bool kuro_sync_should_run(const kuro_rtc_state_t *st, const kuro_settings_t *cfg, int64_t now) {
    int64_t target = sync_target(st, cfg);
    if (now <= 0) return target == 0 && st->sync_requested;
    return target >= 0 && now >= target;
}

uint32_t kuro_seconds_until_next_sync(const kuro_rtc_state_t *st, const kuro_settings_t *cfg, int64_t now) {
    int64_t target = sync_target(st, cfg);
    if (target < 0) return 0;
    if (now <= 0) return st->sync_requested ? 3U : 0U;
    if (target <= now) return st->sync_requested ? 3U : 60U;
    return target - now > 0x7FFFFFFFLL ? 0x7FFFFFFFU : (uint32_t)(target-now);
}

kuro_refresh_mode_t kuro_plan_clock_refresh(const kuro_rtc_state_t *st,
                                            bool fb_integrity_ok,
                                            int target_scene_idx,
                                            bool target_is_night,
                                            int target_yday,
                                            int target_hour,
                                            int target_minute,
                                            uint8_t full_refresh_every,
                                            bool force_full) {
    if (!st || force_full || !fb_integrity_ok) return KURO_REFRESH_FULL;
    if (st->last_rendered_scene_idx < 0) return KURO_REFRESH_FULL;
    if ((int)st->last_rendered_is_night != (int)target_is_night) return KURO_REFRESH_FULL;
    if (st->last_rendered_scene_idx != target_scene_idx) return KURO_REFRESH_FULL;
    if (full_refresh_every > 0 && st->partial_refresh_count >= full_refresh_every) {
        return KURO_REFRESH_FULL;
    }
    if (st->partial_fail_count >= 2) {
        return KURO_REFRESH_FULL;
    }
    if (st->last_rendered_yday != target_yday) {
        return KURO_REFRESH_PARTIAL_TIME_DATE;
    }
    if (st->last_rendered_hour != target_hour || st->last_rendered_minute != target_minute) {
        return KURO_REFRESH_PARTIAL_TIME;
    }
    return KURO_REFRESH_NONE;
}

kuro_wake_plan_t kuro_schedule_next_wake(kuro_page_t page,
                                         int current_second,
                                         int seconds_until_midnight,
                                         uint32_t seconds_until_solar_transition,
                                         uint32_t seconds_until_sync) {
    if (current_second < 0) current_second = 0;
    if (current_second > 59) current_second = 59;
    if (seconds_until_midnight < 1) seconds_until_midnight = 86400;

    kuro_wake_plan_t plan;
    uint32_t best = 60U;
    uint32_t mask = KURO_EVENT_PAGE_TICK;

    switch (page) {
        case KURO_PAGE_CLOCK: {
            uint32_t rem = (uint32_t)(60 - current_second);
            best = rem < 1U ? 60U : rem;
            mask = KURO_EVENT_PAGE_TICK;
            break;
        }
        case KURO_PAGE_CALENDAR:
        case KURO_PAGE_YEAR_PROGRESS:
        case KURO_PAGE_SUNRISE_SUNSET:
            /* Non-clock pages: sleep until midnight; zero 1-min wakeups */
            best = (uint32_t)seconds_until_midnight;
            mask = KURO_EVENT_MIDNIGHT;
            break;
        case KURO_PAGE_TEMP_HUMIDITY:
            best = 1800U; /* 30 minutes */
            mask = KURO_EVENT_PAGE_TICK;
            break;
        case KURO_PAGE_BATTERY_MAINT:
            best = 900U;  /* 15 minutes */
            mask = KURO_EVENT_PAGE_TICK | KURO_EVENT_BAT_CHECK;
            break;
        default:
            best = 60U;
            mask = KURO_EVENT_PAGE_TICK;
            break;
    }

    /* Cap long sleep at 6h so battery safety check is never blind for 24h */
    if (best > KURO_BAT_CHECK_MAX_SEC) {
        best = KURO_BAT_CHECK_MAX_SEC;
        mask = KURO_EVENT_BAT_CHECK;
    } else if (best == KURO_BAT_CHECK_MAX_SEC) {
        mask |= KURO_EVENT_BAT_CHECK;
    }

    /* Midnight rollover check (for Temp/Humidity or Battery pages crossing 00:00) */
    if ((uint32_t)seconds_until_midnight < best) {
        best = (uint32_t)seconds_until_midnight;
        mask = KURO_EVENT_MIDNIGHT;
    } else if ((uint32_t)seconds_until_midnight == best) {
        mask |= KURO_EVENT_MIDNIGHT;
    }

    /* Solar sunrise/sunset transition (0 on polar day/night -> ignored cleanly) */
    if (page == KURO_PAGE_CLOCK && seconds_until_solar_transition > 0U) {
        if (seconds_until_solar_transition < best) {
            best = seconds_until_solar_transition;
            mask = KURO_EVENT_SOLAR;
        } else if (seconds_until_solar_transition == best) {
            mask |= KURO_EVENT_SOLAR;
        }
    }

    /* Weekly SNTP sync due event */
    if (seconds_until_sync > 0U) {
        if (seconds_until_sync < best) {
            best = seconds_until_sync;
            mask = KURO_EVENT_SNTP_SYNC;
        } else if (seconds_until_sync == best) {
            mask |= KURO_EVENT_SNTP_SYNC;
        }
    }

    plan.wake_seconds = best < 1U ? 1U : best;
    plan.event_mask = mask;
    return plan;
}

bool kuro_should_enable_touch_window(kuro_wake_reason_t reason, kuro_page_t page) {
    return page == KURO_PAGE_BATTERY_MAINT && reason == KURO_WAKE_BOOT_BTN;
}

bool kuro_record_rtc_alarm_fault(kuro_rtc_state_t *st, bool pin_still_low) {
    if (!st) return false;
    if (pin_still_low) {
        if (st->rtc_alarm_fault_count < 255) st->rtc_alarm_fault_count++;
        if (st->rtc_alarm_fault_count >= 3) {
            st->rtc_fallback_timer = 1;
            return true;
        }
    } else {
        st->rtc_alarm_fault_count = 0;
    }
    return st->rtc_fallback_timer != 0;
}
