#ifndef KURO_POWER_MANAGER_H
#define KURO_POWER_MANAGER_H

#include <stdbool.h>
#include <stdint.h>
#include "kuro_settings.h"

#define KURO_RTC_STATE_MAGIC      0x4B55524FU /* "KURO" */
#define KURO_RTC_STATE_VER        4U
#define KURO_PAGE_COUNT           6

#define KURO_SHUTDOWN_BAT_MV      3350U
#define KURO_SHUTDOWN_BAT_PCT     3U
#define KURO_BAT_CHECK_MAX_SEC    21600U      /* Max 6h between battery safety checks on long-sleep pages */

typedef enum {
    KURO_PAGE_CLOCK = 0,
    KURO_PAGE_CALENDAR = 1,
    KURO_PAGE_YEAR_PROGRESS = 2,
    KURO_PAGE_SUNRISE_SUNSET = 3,
    KURO_PAGE_TEMP_HUMIDITY = 4,
    KURO_PAGE_BATTERY_MAINT = 5
} kuro_page_t;

typedef enum {
    KURO_WAKE_COLD_BOOT = 0,
    KURO_WAKE_BOOT_BTN = 1,
    KURO_WAKE_PWR_BTN = 2,
    KURO_WAKE_RTC_ALARM = 3,
    KURO_WAKE_INTERNAL_TIMER = 4
} kuro_wake_reason_t;

typedef enum {
    KURO_LED_ALERT_OFF = 0,
    KURO_LED_ALERT_WARN_1BLINK = 1,
    KURO_LED_ALERT_CRIT_2BLINK = 2
} kuro_led_alert_mode_t;

typedef enum {
    KURO_REFRESH_NONE = 0,
    KURO_REFRESH_PARTIAL_TIME = 1,
    KURO_REFRESH_PARTIAL_TIME_DATE = 2,
    KURO_REFRESH_FULL = 3
} kuro_refresh_mode_t;

typedef enum {
    KURO_EVENT_PAGE_TICK  = (1U << 0),
    KURO_EVENT_MIDNIGHT   = (1U << 1),
    KURO_EVENT_SOLAR      = (1U << 2),
    KURO_EVENT_SNTP_SYNC  = (1U << 3),
    KURO_EVENT_BAT_CHECK  = (1U << 4)
} kuro_wake_event_mask_t;

typedef struct {
    uint32_t wake_seconds;
    uint32_t event_mask;
} kuro_wake_plan_t;

typedef struct {
    uint32_t magic;
    uint16_t schema_ver;
    uint16_t length;
    uint8_t  current_page;
    uint8_t  partial_refresh_count;
    uint8_t  partial_fail_count;
    uint8_t  epd_fail_count;
    uint8_t  rtc_alarm_fault_count;
    uint8_t  rtc_fallback_timer;
    uint8_t  sync_retry_pending;    /* 1 = bounded single next-day retry after failed sync */
    /* Filtered battery estimation */
    uint8_t  sync_requested;
    uint8_t  display_bat_pct;
    uint8_t  last_bat_valid;
    uint8_t  last_bat_pct;
    uint8_t  filtered_bat_pct;
    uint8_t  warn_consecutive;
    uint8_t  crit_consecutive;
    uint16_t last_bat_mv;
    /* Last committed EPD state & RTC framebuffer integrity */
    int16_t  last_rendered_scene_idx;
    uint8_t  last_rendered_is_night;
    uint8_t  fb_valid;
    uint32_t fb_crc32;
    int32_t  last_rendered_yday;
    int8_t   last_rendered_hour;
    int8_t   last_rendered_minute;
    /* Cached environment & sync metadata */
    int16_t  last_temp_c_x10;
    uint16_t last_rh_x10;
    int64_t  last_sync_epoch;       /* UTC epoch of last successful SNTP sync */
    int64_t  last_sync_attempt_epoch;
    uint32_t crc32;
} kuro_rtc_state_t;

uint32_t kuro_crc32(const uint8_t *data, uint32_t len);
void kuro_rtc_state_init_default(kuro_rtc_state_t *st);
bool kuro_rtc_state_validate(const kuro_rtc_state_t *st);
void kuro_rtc_state_seal(kuro_rtc_state_t *st);

/* RTC retained framebuffer CRC32 integrity verification */
void kuro_rtc_fb_seal(kuro_rtc_state_t *st, const uint8_t fb[5000]);
bool kuro_rtc_fb_verify(const kuro_rtc_state_t *st, const uint8_t fb[5000]);

void kuro_battery_update_filter(kuro_rtc_state_t *st, const kuro_settings_t *cfg,
                                bool valid, uint8_t pct, uint16_t mv);
kuro_led_alert_mode_t kuro_calc_green_led_alert(const kuro_rtc_state_t *st, const kuro_settings_t *cfg);
bool kuro_is_safe_shutdown_battery(const kuro_rtc_state_t *st);

/* Weekly SNTP sync policy (every 7 days; skip when battery < 20%; bounded single next-day retry) */
bool     kuro_sync_should_run(const kuro_rtc_state_t *st, const kuro_settings_t *cfg, int64_t now_utc_epoch);
uint32_t kuro_seconds_until_next_sync(const kuro_rtc_state_t *st, const kuro_settings_t *cfg, int64_t now_utc_epoch);

/* Clock refresh planner (requires verified RTC framebuffer CRC32 for partial refresh) */
kuro_refresh_mode_t kuro_plan_clock_refresh(const kuro_rtc_state_t *st,
                                            bool fb_integrity_ok,
                                            int target_scene_idx,
                                            bool target_is_night,
                                            int target_yday,
                                            int target_hour,
                                            int target_minute,
                                            uint8_t full_refresh_every,
                                            bool force_full);

/* Unified wakeup scheduler combining page tick, midnight, solar transition, SNTP sync, and battery check */
kuro_wake_plan_t kuro_schedule_next_wake(kuro_page_t page,
                                         int current_second,
                                         int seconds_until_midnight,
                                         uint32_t seconds_until_solar_transition,
                                         uint32_t seconds_until_sync);

bool kuro_should_enable_touch_window(kuro_wake_reason_t reason, kuro_page_t page);
bool kuro_record_rtc_alarm_fault(kuro_rtc_state_t *st, bool pin_still_low);

#endif /* KURO_POWER_MANAGER_H */
