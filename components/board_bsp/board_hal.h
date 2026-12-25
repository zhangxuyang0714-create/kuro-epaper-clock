#ifndef KURO_BOARD_HAL_H
#define KURO_BOARD_HAL_H

#include <stdbool.h>
#include <stdint.h>
#include "kuro_settings.h"
#include "power_manager.h"
#include "time_service.h"

/*
 * Hardware Abstraction Layer for Waveshare ESP32-S3-Touch-ePaper-1.54 (SKU 34211).
 * [PENDING_P0_VERIFY]: All GPIO assignments, LED polarity/visibility, and power rails
 * MUST be verified during P0 read-only hardware audit before production flashing.
 */

typedef enum {
    KURO_OK = 0,
    KURO_ERR_TIMEOUT = -1,
    KURO_ERR_I2C = -2,
    KURO_ERR_NOT_READY = -3,
    KURO_ERR_INVALID_ARG = -4,
    KURO_ERR_WIFI = -5
} kuro_err_t;

/* Power latch, buttons, timing & peripheral rails */
kuro_err_t kuro_hal_power_init_early(void);
void       kuro_hal_vbat_latch_set(bool on);
void       kuro_hal_audio_power_off(void);
bool       kuro_hal_pwr_btn_is_pressed(void);
bool       kuro_hal_boot_btn_is_pressed(void);
void       kuro_hal_delay_ms(uint32_t ms);
kuro_wake_reason_t kuro_hal_get_wake_reason(void);
void       kuro_hal_enter_deep_sleep(uint32_t fallback_timer_sec, bool use_rtc_ext1, bool keep_epd_power_rail);
void       kuro_hal_safe_shutdown(bool rtc_keeps_time_on_hard_off);

/* Settings persistence (NVS on ESP32-S3, mockable on host) */
bool       kuro_hal_settings_init_and_load(kuro_settings_t *cfg);
bool       kuro_hal_settings_save(const kuro_settings_t *cfg);

/* Onboard Green User LED (GPIO3 — [PENDING_P0_VERIFY] polarity, shell visibility & power) */
void       kuro_hal_green_led_off(void);
void       kuro_hal_green_led_blink(uint8_t count, uint16_t pulse_ms);

/* EPD 200x200 (SSD1681 compatible) — bounded BUSY timeout mandatory */
void       kuro_hal_epd_set_prev_fb(const uint8_t prev_fb[5000]);
kuro_err_t kuro_hal_epd_init_full(void);
kuro_err_t kuro_hal_epd_init_partial(void);
kuro_err_t kuro_hal_epd_refresh_full(const uint8_t fb[5000]);
kuro_err_t kuro_hal_epd_refresh_partial_rect(const uint8_t fb[5000], int x, int y, int w, int h);
kuro_err_t kuro_hal_epd_sleep(void);

/* PCF85063 RTC (always stored in UTC) */
kuro_err_t kuro_hal_rtc_read_utc(kuro_datetime_t *utc_out);
kuro_err_t kuro_hal_rtc_write_utc(const kuro_datetime_t *utc_in);
kuro_err_t kuro_hal_rtc_clear_alarm_and_check_int(bool *int_still_low_out);
kuro_err_t kuro_hal_rtc_set_alarm_after_sec(uint32_t seconds);

/* SHTC3 Temp/Humidity */
kuro_err_t kuro_hal_shtc3_read(int16_t *temp_c_x10, uint16_t *rh_x10);

/* Battery ADC (200K/200K divider -> GPIO4 [PENDING_P0_VERIFY]) */
kuro_err_t kuro_hal_battery_read(uint16_t *mv_out, uint8_t *est_pct_out);

/* FT6336 Touch (active ONLY during physical button-triggered window) */
kuro_err_t kuro_hal_touch_sleep(void);
kuro_err_t kuro_hal_touch_wake(void);
bool       kuro_hal_touch_poll(uint16_t *x, uint16_t *y);

/* Network services: weekly STA SNTP sync (20s timeout) & Page 6 AP maintenance portal */
kuro_err_t kuro_hal_wifi_sntp_sync(const kuro_settings_t *cfg, kuro_datetime_t *utc_out);
kuro_err_t kuro_hal_run_ap_portal(kuro_settings_t *cfg, const char *ssid, const char *pass, bool *cfg_changed_out);

#endif /* KURO_BOARD_HAL_H */
