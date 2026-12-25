#include "kuro_settings.h"
#include <stdio.h>
#include <string.h>

void kuro_settings_set_defaults(kuro_settings_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->schema_ver = KURO_SETTINGS_SCHEMA_VER;
    /* Fresh installs use UTC and neutral coordinates until configured. */
    cfg->temp_offset_x10 = 0;
    cfg->rh_offset_x10 = 0;
    cfg->auto_sync_enabled = 1;
    cfg->sync_interval_days = 7;
    cfg->retry_next_day = 1;
    cfg->full_refresh_every = 30;
    cfg->led_alert_enabled = 1;
    cfg->led_warn_pct = 20;
    cfg->led_crit_pct = 10;
    cfg->led_blink_ms = 100;
    snprintf(cfg->ntp_server, sizeof(cfg->ntp_server), "%s", "pool.ntp.org");
}

bool kuro_settings_validate_and_clamp(kuro_settings_t *cfg) {
    if (!cfg) return false;
    cfg->schema_ver = KURO_SETTINGS_SCHEMA_VER;
    if (cfg->tz_offset_min < -720) cfg->tz_offset_min = -720;
    if (cfg->tz_offset_min > 840) cfg->tz_offset_min = 840;
    if (cfg->lat_deg < -89.9) cfg->lat_deg = -89.9;
    if (cfg->lat_deg > 89.9) cfg->lat_deg = 89.9;
    if (cfg->lon_deg < -180.0) cfg->lon_deg = -180.0;
    if (cfg->lon_deg > 180.0) cfg->lon_deg = 180.0;
    if (cfg->temp_offset_x10 < -100) cfg->temp_offset_x10 = -100;
    if (cfg->temp_offset_x10 > 100) cfg->temp_offset_x10 = 100;
    if (cfg->rh_offset_x10 < -200) cfg->rh_offset_x10 = -200;
    if (cfg->rh_offset_x10 > 200) cfg->rh_offset_x10 = 200;
    if (cfg->sync_interval_days < 1) cfg->sync_interval_days = 1;
    if (cfg->sync_interval_days > 30) cfg->sync_interval_days = 30;
    if (cfg->full_refresh_every < 5) cfg->full_refresh_every = 5;
    if (cfg->full_refresh_every > 120) cfg->full_refresh_every = 120;

    cfg->led_alert_enabled = cfg->led_alert_enabled ? 1 : 0;
    if (cfg->led_warn_pct < 10) cfg->led_warn_pct = 10;
    if (cfg->led_warn_pct > 40) cfg->led_warn_pct = 40;
    if (cfg->led_crit_pct < 5) cfg->led_crit_pct = 5;
    if (cfg->led_crit_pct >= cfg->led_warn_pct) {
        cfg->led_crit_pct = (uint8_t)(cfg->led_warn_pct - 5);
    }
    if (cfg->led_blink_ms < 50) cfg->led_blink_ms = 50;
    if (cfg->led_blink_ms > 300) cfg->led_blink_ms = 300;

    if (cfg->ntp_server[0] == '\0') {
        snprintf(cfg->ntp_server, sizeof(cfg->ntp_server), "%s", "pool.ntp.org");
    }
    cfg->wifi_ssid[sizeof(cfg->wifi_ssid) - 1] = '\0';
    cfg->wifi_pass[sizeof(cfg->wifi_pass) - 1] = '\0';
    return true;
}

int kuro_settings_export_json_safe(const kuro_settings_t *cfg, char *out_buf, int out_len) {
    if (!cfg || !out_buf || out_len <= 0) return -1;
    return snprintf(
        out_buf, (size_t)out_len,
        "{\"schema\":%u,"
        "\"temp_off_x10\":%d,\"rh_off_x10\":%d,\"auto_sync\":%u,"
        "\"sync_days\":%u,\"full_refresh_every\":%u,"
        "\"led_alert_enabled\":%u,\"led_warn_pct\":%u,\"led_crit_pct\":%u,\"led_blink_ms\":%u,"
        "\"wifi_configured\":%s}",
        (unsigned)cfg->schema_ver,
        (int)cfg->temp_offset_x10, (int)cfg->rh_offset_x10,
        (unsigned)cfg->auto_sync_enabled,
        (unsigned)cfg->sync_interval_days,
        (unsigned)cfg->full_refresh_every,
        (unsigned)cfg->led_alert_enabled,
        (unsigned)cfg->led_warn_pct,
        (unsigned)cfg->led_crit_pct,
        (unsigned)cfg->led_blink_ms,
        (cfg->wifi_ssid[0] != '\0') ? "true" : "false"
    );
}

#ifdef ESP_PLATFORM
#include "nvs_flash.h"
#include "nvs.h"

bool kuro_settings_nvs_init(void) {
    esp_err_t err = nvs_flash_init();
    return err == ESP_OK;
}

bool kuro_settings_load_nvs(kuro_settings_t *cfg) {
    kuro_settings_set_defaults(cfg);
    nvs_handle_t h;
    if (nvs_open("kuro_cfg", NVS_READONLY, &h) != ESP_OK) return false;
    size_t sz = sizeof(*cfg);
    esp_err_t err = nvs_get_blob(h, "cfg_v2", cfg, &sz);
    nvs_close(h);
    if (err != ESP_OK || sz != sizeof(*cfg) || cfg->schema_ver != KURO_SETTINGS_SCHEMA_VER) {
        kuro_settings_set_defaults(cfg);
        return false;
    }
    kuro_settings_validate_and_clamp(cfg);
    return true;
}

bool kuro_settings_save_nvs(const kuro_settings_t *cfg) {
    if (!cfg) return false;
    kuro_settings_t clean = *cfg;
    kuro_settings_validate_and_clamp(&clean);
    nvs_handle_t h;
    if (nvs_open("kuro_cfg", NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_blob(h, "cfg_v2", &clean, sizeof(clean));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
}
#endif
