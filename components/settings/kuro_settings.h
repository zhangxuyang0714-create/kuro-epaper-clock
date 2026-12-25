#ifndef KURO_SETTINGS_H
#define KURO_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

#define KURO_SETTINGS_SCHEMA_VER 2U

typedef struct {
    uint16_t schema_ver;
    int16_t  tz_offset_min;      /* Default 0 */
    double   lat_deg;            /* Default 0 */
    double   lon_deg;            /* Default 0 */
    int16_t  temp_offset_x10;    /* Manual calibration offset (-100..+100) */
    int16_t  rh_offset_x10;      /* Manual calibration offset (-200..+200) */
    uint8_t  auto_sync_enabled;  /* Default: 1 (every 7 days) */
    uint8_t  sync_interval_days; /* Default: 7 */
    uint8_t  retry_next_day;     /* Default: 1 */
    uint8_t  full_refresh_every; /* Default: 30 partials (tune in P4) */
    /* V2/V3 Onboard Green LED (GPIO3) Low-Battery Alert Settings */
    uint8_t  led_alert_enabled;  /* Default: 1 */
    uint8_t  led_warn_pct;       /* Default: 20 (10%..<20% -> 1 blink) */
    uint8_t  led_crit_pct;       /* Default: 10 (<10% -> 2 blinks) */
    uint16_t led_blink_ms;       /* Default: 100 ms (50..300 ms) */
    char     ntp_server[48];     /* Default: "pool.ntp.org" */
    char     wifi_ssid[33];      /* Saved in NVS; never echoed plaintext */
    char     wifi_pass[65];      /* Saved in NVS; never echoed or logged */
} kuro_settings_t;

void kuro_settings_set_defaults(kuro_settings_t *cfg);
bool kuro_settings_validate_and_clamp(kuro_settings_t *cfg);
int  kuro_settings_export_json_safe(const kuro_settings_t *cfg, char *out_buf, int out_len);

#ifdef ESP_PLATFORM
bool kuro_settings_nvs_init(void);
bool kuro_settings_load_nvs(kuro_settings_t *cfg);
bool kuro_settings_save_nvs(const kuro_settings_t *cfg); /* Low-frequency ONLY */
#endif

#endif /* KURO_SETTINGS_H */
