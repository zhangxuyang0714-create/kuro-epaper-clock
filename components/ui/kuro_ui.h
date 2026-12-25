#ifndef KURO_UI_H
#define KURO_UI_H

#include <stdbool.h>
#include <stdint.h>
#include "gfx_1bit.h"
#include "power_manager.h"
#include "time_service.h"

enum { KURO_AP_X=10, KURO_SYNC_X=104, KURO_ACTION_Y=146, KURO_ACTION_W=86, KURO_ACTION_H=34 };
typedef enum {
    SYNC_LAST, SYNC_SETUP, SYNC_DISABLED, SYNC_PENDING, SYNC_LOW,
    SYNC_RETRY, SYNC_FAILED, SYNC_ACTIVE, SYNC_OK, SYNC_ADC_ERROR
} kuro_sync_ui_t;

/* KURO V2 UI Model:
 * - Page 1 (Full-Screen Seasonal Clock): ZERO battery icon, ZERO battery %, ZERO status bar.
 * - Pages 2-5: ZERO battery/Wi-Fi/charging/sync indicators.
 * - Page 6 (Battery / Maintenance): ONLY page displaying real battery %, voltage & Green LED alert config.
 */
typedef struct {
    kuro_datetime_t now;
    double lat_deg;
    double lon_deg;
    int tz_offset_min;
    int16_t temp_c_x10;
    uint16_t rh_x10;
    bool env_valid;
    uint8_t bat_pct;
    uint16_t bat_mv;
    bool bat_valid;
    /* Green LED alert summary (shown ONLY on Page 6 Maintenance) */
    bool led_alert_enabled;
    uint8_t led_warn_pct;
    uint8_t led_crit_pct;
    uint16_t led_blink_ms;
    bool ap_active;
    kuro_sync_ui_t sync_status;
    char ap_ssid[24];
    char ap_pass[16];
    char last_sync_label[16];  /* e.g. "12/07" or "--" */
    const char *fw_version;
} kuro_ui_model_t;

void kuro_ui_render_page(kuro_fb_t *fb, kuro_page_t page, const kuro_ui_model_t *m);
void kuro_ui_render_clock_time_only(kuro_fb_t *fb, const kuro_ui_model_t *m, bool is_night);
void kuro_ui_render_clock_date_only(kuro_fb_t *fb, const kuro_ui_model_t *m, bool is_night);
void kuro_ui_render_shutdown(kuro_fb_t *fb, bool low_battery_shutdown);

#endif /* KURO_UI_H */
