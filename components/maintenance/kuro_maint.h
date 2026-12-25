#ifndef KURO_MAINT_H
#define KURO_MAINT_H

#include <stdbool.h>
#include <stdint.h>
#include "kuro_settings.h"
#include "time_service.h"

#define KURO_AP_IDLE_TIMEOUT_SEC  300U   /* 5 min idle timeout */
#define KURO_AP_MAX_TIMEOUT_SEC   900U   /* 15 min hard cap */
#define KURO_SNTP_TIMEOUT_MS      20000U /* 20 s bounded STA+SNTP timeout */

typedef struct {
    char ssid[24];
    char pass[16];
    char csrf[24];
} kuro_ap_session_t;

/* Portable C99 helpers (unit-tested on Linux host AND used on ESP32-S3) */
void kuro_maint_init_session(kuro_ap_session_t *sess, uint32_t entropy_seed);
int  kuro_maint_url_decode(const char *src, char *dst, int dst_len);
int  kuro_maint_render_html(const kuro_settings_t *cfg, const kuro_ap_session_t *sess,
                            char *out_buf, int out_len);

/* Parses URL-encoded POST /api/save body, validates CSRF token, updates & clamps cfg.
 * Blank password field keeps existing wifi_pass intact.
 */
bool kuro_maint_apply_form_post(kuro_settings_t *cfg, const kuro_ap_session_t *sess,
                                const char *form_body, bool *changed_out);

#ifdef ESP_PLATFORM
/* Real ESP-IDF 5.5.3 SoftAP + esp_http_server + STA SNTP implementations */
bool kuro_esp_run_ap_portal(kuro_settings_t *cfg, const kuro_ap_session_t *sess, bool *cfg_changed_out);
bool kuro_esp_wifi_sntp_sync(const kuro_settings_t *cfg, kuro_datetime_t *utc_out);
#endif

#endif /* KURO_MAINT_H */
