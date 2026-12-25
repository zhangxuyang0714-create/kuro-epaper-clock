#include "kuro_app.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
static RTC_DATA_ATTR kuro_rtc_state_t s_rtc_state;
static RTC_DATA_ATTR kuro_fb_t s_last_fb;
#else
static kuro_rtc_state_t s_rtc_state;
static kuro_fb_t s_last_fb;
#endif

void app_main(void) {
    kuro_app_run_cycle(&s_rtc_state, &s_last_fb);
}
