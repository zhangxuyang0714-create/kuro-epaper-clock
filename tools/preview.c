/* Render sample data through the same framebuffer code used on the device. */
#include <stdio.h>
#include "kuro_ui.h"
#include "kuro_app.h"

int main(void) {
    kuro_ui_model_t model = {
        .now = {2026, 4, 14, 8, 24, 0, true},
        .lat_deg = 35.0, .env_valid = true, .temp_c_x10 = 223, .rh_x10 = 520,
        .bat_valid = true, .bat_pct = 85, .bat_mv = 3980, .led_alert_enabled = true,
        .led_warn_pct = 20, .led_crit_pct = 10, .fw_version = KURO_FW_VERSION_STR,
        .last_sync_label = "04/14 08:20"
    };
    const int months[] = {4, 7, 10, 1};
    const int hours[] = {8, 13, 17, 22};
    const kuro_page_t pages[] = {KURO_PAGE_CALENDAR, KURO_PAGE_SUNRISE_SUNSET,
        KURO_PAGE_TEMP_HUMIDITY, KURO_PAGE_BATTERY_MAINT};
    for (int i=0; i<8; ++i) {
        kuro_fb_t fb;
        int k = i < 4 ? i : 0;
        model.now.month = months[k];
        model.now.hour = hours[k];
        kuro_ui_render_page(&fb, i < 4 ? KURO_PAGE_CLOCK : pages[i-4], &model);
        if (fwrite(fb.buf, 1, KURO_FB_BYTES, stdout) != KURO_FB_BYTES) return 1;
    }
    return 0;
}
