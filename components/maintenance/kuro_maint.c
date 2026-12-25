#include "kuro_maint.h"
#include "kuro_webapp_html.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_random.h"
static uint32_t session_random(uint32_t *unused) {
    (void)unused;
    return esp_random();
}
#else
/* Deterministic source for host tests only. */
static uint32_t session_random(uint32_t *s) {
    uint32_t x = *s ? *s : 0xA5A55A5AU;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

#endif

void kuro_maint_init_session(kuro_ap_session_t *sess, uint32_t entropy_seed) {
    if (!sess) return;
    static const char k_alpha[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    uint32_t rng = entropy_seed ^ 0x4B55524FU;
    snprintf(sess->ssid, sizeof(sess->ssid), "KURO-%04X", (unsigned)(session_random(&rng) & 0xFFFFU));
    for (int i = 0; i < 8; i++) {
        sess->pass[i] = k_alpha[session_random(&rng) % (sizeof(k_alpha) - 1)];
    }
    sess->pass[8] = '\0';
    for (int i = 0; i < 16; i++) {
        sess->csrf[i] = k_alpha[session_random(&rng) % (sizeof(k_alpha) - 1)];
    }
    sess->csrf[16] = '\0';
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int kuro_maint_url_decode(const char *src, char *dst, int dst_len) {
    if (!src || !dst || dst_len <= 0) return -1;
    int di = 0;
    for (int i = 0; src[i] != '\0' && di < dst_len - 1; i++) {
        if (src[i] == '+') {
            dst[di++] = ' ';
        } else if (src[i] == '%' && src[i + 1] && src[i + 2]) {
            int hi = hex_val(src[i + 1]);
            int lo = hex_val(src[i + 2]);
            if (hi >= 0 && lo >= 0) {
                dst[di++] = (char)((hi << 4) | lo);
                i += 2;
            } else {
                dst[di++] = src[i];
            }
        } else {
            dst[di++] = src[i];
        }
    }
    dst[di] = '\0';
    return di;
}

static bool append_str(char *buf, int buf_len, int *pos, const char *s) {
    while (*s && *pos < buf_len - 1) {
        buf[(*pos)++] = *s++;
    }
    buf[*pos] = '\0';
    return (*s == '\0');
}

int kuro_maint_render_html(const kuro_settings_t *cfg, const kuro_ap_session_t *sess,
                           char *out_buf, int out_len) {
    if (!cfg || !sess || !out_buf || out_len <= 1) return -1;
    char s_lat[24], s_lon[24], s_tz[16], s_lw[8], s_lc[8], s_lms[12];
    snprintf(s_lat, sizeof(s_lat), "%.4f", cfg->lat_deg);
    snprintf(s_lon, sizeof(s_lon), "%.4f", cfg->lon_deg);
    snprintf(s_tz,  sizeof(s_tz),  "%d", (int)cfg->tz_offset_min);

    snprintf(s_lw,  sizeof(s_lw),  "%u", (unsigned)cfg->led_warn_pct);
    snprintf(s_lc,  sizeof(s_lc),  "%u", (unsigned)cfg->led_crit_pct);
    snprintf(s_lms, sizeof(s_lms), "%u", (unsigned)cfg->led_blink_ms);

    struct { const char *tok; const char *val; } reps[] = {
        { "__CSRF__",     sess->csrf },
        { "__LAT__",      s_lat },
        { "__LON__",      s_lon },
        { "__TZ__",       s_tz },
        { "__ON__", cfg->led_alert_enabled ? "selected" : "" },
        { "__OFF__", cfg->led_alert_enabled ? "" : "selected" },
        { "__LED_WARN__", s_lw },
        { "__LED_CRIT__", s_lc },
        { "__LED_MS__",   s_lms },
        { "__SSID__",     cfg->wifi_ssid },
        { "__NTP__",      cfg->ntp_server },
    };

    int pos = 0;
    const char *p = KURO_WEBAPP_HTML;
    while (*p && pos < out_len - 1) {
        bool matched = false;
        if (*p == '_' && p[1] == '_') {
            for (size_t r = 0; r < sizeof(reps) / sizeof(reps[0]); r++) {
                size_t tlen = strlen(reps[r].tok);
                if (strncmp(p, reps[r].tok, tlen) == 0) {
                    for (const char *v = reps[r].val; *v; ++v) {
                        char c[2] = {*v, 0};
                        const char *text = *v == 39 ? "&#39;" : *v == '&' ? "&amp;" :
                                           *v == '<' ? "&lt;" : *v == '>' ? "&gt;" : c;
                        if (!append_str(out_buf, out_len, &pos, text)) return -1;
                    }
                    p += tlen;
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) {
            out_buf[pos++] = *p++;
        }
    }
    out_buf[pos] = '\0';
    return *p ? -1 : pos;
}

bool kuro_maint_apply_form_post(kuro_settings_t *cfg, const kuro_ap_session_t *sess,
                                const char *form_body, bool *changed_out) {
    if (!cfg || !sess || !form_body) return false;
    if (changed_out) *changed_out = false;

    kuro_settings_t next = *cfg;
    bool csrf_ok = false;

    const char *p = form_body;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', pair_len);
        if (eq) {
            char key[32], raw_val[256], val[128];
            size_t klen = (size_t)(eq - p);
            size_t vlen = pair_len - klen - 1;
            if (klen >= sizeof(key)) klen = sizeof(key) - 1;
            if (vlen >= sizeof(raw_val)) return false;
            memcpy(key, p, klen); key[klen] = '\0';
            memcpy(raw_val, eq + 1, vlen); raw_val[vlen] = '\0';
            kuro_maint_url_decode(raw_val, val, (int)sizeof(val));

            if (strcmp(key, "csrf") == 0) {
                csrf_ok = (strcmp(val, sess->csrf) == 0);
            } else if (strcmp(key, "lat") == 0 && val[0]) {
                next.lat_deg = strtod(val, NULL);
            } else if (strcmp(key, "lon") == 0 && val[0]) {
                next.lon_deg = strtod(val, NULL);
            } else if (strcmp(key, "tz") == 0 && val[0]) {
                next.tz_offset_min = (int16_t)strtol(val, NULL, 10);
            } else if (strcmp(key, "led_en") == 0 && val[0]) {
                next.led_alert_enabled = (uint8_t)(strtol(val, NULL, 10) ? 1 : 0);
            } else if (strcmp(key, "led_warn") == 0 && val[0]) {
                next.led_warn_pct = (uint8_t)strtol(val, NULL, 10);
            } else if (strcmp(key, "led_crit") == 0 && val[0]) {
                next.led_crit_pct = (uint8_t)strtol(val, NULL, 10);
            } else if (strcmp(key, "led_ms") == 0 && val[0]) {
                next.led_blink_ms = (uint16_t)strtol(val, NULL, 10);
            } else if (strcmp(key, "ssid") == 0 || strcmp(key, "wifi_ssid") == 0) {
                if (strlen(val) >= sizeof(next.wifi_ssid)) return false;
                snprintf(next.wifi_ssid, sizeof(next.wifi_ssid), "%.*s",
                         (int)(sizeof(next.wifi_ssid) - 1U), val);
            } else if ((strcmp(key, "pass") == 0 || strcmp(key, "wifi_pass") == 0) && val[0] != '\0') {
                /* Blank password keeps existing saved password */
                if (strlen(val) >= sizeof(next.wifi_pass)) return false;
                snprintf(next.wifi_pass, sizeof(next.wifi_pass), "%.*s",
                         (int)(sizeof(next.wifi_pass) - 1U), val);
            } else if (strcmp(key, "ntp") == 0 && val[0]) {
                snprintf(next.ntp_server, sizeof(next.ntp_server), "%.*s",
                         (int)(sizeof(next.ntp_server) - 1U), val);
            }
        }
        if (!amp) break;
        p = amp + 1;
    }

    if (!csrf_ok) return false;
    kuro_settings_validate_and_clamp(&next);
    if (memcmp(&next, cfg, sizeof(next)) != 0) {
        *cfg = next;
        if (changed_out) *changed_out = true;
    }
    return true;
}

#ifdef ESP_PLATFORM
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <time.h>

typedef struct {
    kuro_settings_t *cfg;
    const kuro_ap_session_t *sess;
    volatile bool exit_requested;
    volatile bool cfg_changed;
    volatile int64_t last_activity_us;
} ap_ctx_t;

static esp_err_t handle_get_root(httpd_req_t *req) {
    ap_ctx_t *ctx = (ap_ctx_t *)req->user_ctx;
    ctx->last_activity_us = esp_timer_get_time();
    char *html = (char *)malloc(4096);
    if (!html) return httpd_resp_send_500(req);
    int len = kuro_maint_render_html(ctx->cfg, ctx->sess, html, 4096);
    if (len < 0) { free(html); return httpd_resp_send_500(req); }
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    esp_err_t err = httpd_resp_send(req, html, len);
    free(html);
    return err;
}

static esp_err_t handle_get_config(httpd_req_t *req) {
    ap_ctx_t *ctx = (ap_ctx_t *)req->user_ctx;
    ctx->last_activity_us = esp_timer_get_time();
    char json[512];
    int len = kuro_settings_export_json_safe(ctx->cfg, json, sizeof(json));
    if (len < 0 || (size_t)len >= sizeof(json)) return httpd_resp_send_500(req);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, len);
}

static esp_err_t handle_post_save(httpd_req_t *req) {
    ap_ctx_t *ctx = (ap_ctx_t *)req->user_ctx;
    ctx->last_activity_us = esp_timer_get_time();
    if (req->content_len <= 0 || req->content_len >= 1024) {
        ESP_LOGW("kuro_ap", "POST /api/save invalid content_len=%d", req->content_len);
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "提交内容过长。");
    }
    char body[1024];
    int total = 0;
    while (total < req->content_len) {
        int recvd = httpd_req_recv(req, body + total, req->content_len - total);
        if (recvd == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (recvd <= 0) {
            ESP_LOGW("kuro_ap", "POST /api/save recv failed at %d/%d", total, req->content_len);
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "接收失败，请重试。");
        }
        total += recvd;
    }
    body[total] = '\0';

    bool changed = false;
    kuro_settings_t candidate = *ctx->cfg;
    if (!kuro_maint_apply_form_post(&candidate, ctx->sess, body, &changed)) {
        ESP_LOGW("kuro_ap", "POST /api/save CSRF rejected (len=%d)", total);
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "请刷新页面，并检查网络名称和密码长度。");
    }
    if (changed) {
        if (!kuro_settings_save_nvs(&candidate)) {
            ESP_LOGE("kuro_ap", "POST /api/save NVS write failed");
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "保存失败，请重试。");
        }
        *ctx->cfg = candidate;
        ctx->cfg_changed = true;
    }
    ctx->exit_requested = true;
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, "<!doctype html><html lang=zh-CN><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><body style='font:16px system-ui;padding:24px;color:#205b46'><h2>设置已保存</h2><p>热点即将关闭。网络或时间服务器有变更时，时钟会自动尝试校时。</p></body></html>");
}

static esp_err_t handle_post_exit(httpd_req_t *req) {
    ap_ctx_t *ctx = (ap_ctx_t *)req->user_ctx;
    ctx->exit_requested = true;
    return httpd_resp_sendstr(req, "正在退出热点。");
}

static void wifi_netif_ensure_init(void) {
    static bool s_inited = false;
    if (!s_inited) {
        (void)esp_netif_init();
        (void)esp_event_loop_create_default();
        s_inited = true;
    }
}

bool kuro_esp_run_ap_portal(kuro_settings_t *cfg, const kuro_ap_session_t *sess, bool *cfg_changed_out) {
    if (!cfg || !sess) return false;
    wifi_netif_ensure_init();

    esp_netif_t *ap_netif = esp_netif_create_default_wifi_ap();
    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&wcfg) != ESP_OK) {
        if (ap_netif) esp_netif_destroy_default_wifi(ap_netif);
        return false;
    }

    wifi_config_t ap_cfg;
    memset(&ap_cfg, 0, sizeof(ap_cfg));
    snprintf((char *)ap_cfg.ap.ssid, sizeof(ap_cfg.ap.ssid), "%s", sess->ssid);
    ap_cfg.ap.ssid_len = (uint8_t)strlen(sess->ssid);
    snprintf((char *)ap_cfg.ap.password, sizeof(ap_cfg.ap.password), "%s", sess->pass);
    ap_cfg.ap.channel = 1;
    ap_cfg.ap.max_connection = 2;
    ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;

    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    esp_wifi_start();

    ap_ctx_t ctx = { cfg, sess, false, false, esp_timer_get_time() };
    httpd_handle_t server = NULL;
    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.lru_purge_enable = true;
    hcfg.stack_size = 8192; /* Prevent stack overflow in POST /api/save + NVS commit */


    if (httpd_start(&server, &hcfg) == ESP_OK) {
        httpd_uri_t u_root = { "/",           HTTP_GET,  handle_get_root,   &ctx };
        httpd_uri_t u_cfg  = { "/api/config", HTTP_GET,  handle_get_config, &ctx };
        httpd_uri_t u_save = { "/api/save",   HTTP_POST, handle_post_save,  &ctx };
        httpd_uri_t u_exit = { "/api/exit",   HTTP_POST, handle_post_exit,  &ctx };
        httpd_register_uri_handler(server, &u_root);
        httpd_register_uri_handler(server, &u_cfg);
        httpd_register_uri_handler(server, &u_save);
        httpd_register_uri_handler(server, &u_exit);

        /* Wait for any button held during entry to be released, then allow BOOT/PWR to exit AP */
        bool btn_armed = false;
        int64_t start_us = esp_timer_get_time();
        while (!ctx.exit_requested) {
            bool any_btn = (gpio_get_level(GPIO_NUM_0) == 0) || (gpio_get_level(GPIO_NUM_18) == 0);
            if (!btn_armed) {
                if (!any_btn) btn_armed = true;
            } else if (any_btn) {
                ESP_LOGI("kuro_ap", "Physical button pressed — exiting AP mode");
                ctx.exit_requested = true;
                break;
            }
            int64_t now_us = esp_timer_get_time();
            if ((now_us - ctx.last_activity_us) >= (int64_t)KURO_AP_IDLE_TIMEOUT_SEC * 1000000LL) break;
            if ((now_us - start_us) >= (int64_t)KURO_AP_MAX_TIMEOUT_SEC * 1000000LL) break;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        vTaskDelay(pdMS_TO_TICKS(1500)); /* Let mobile browser receive full HTTP response before teardown */
        httpd_stop(server);
    }

    esp_wifi_stop();
    esp_wifi_deinit();
    if (ap_netif) esp_netif_destroy_default_wifi(ap_netif);
    if (cfg_changed_out) *cfg_changed_out = ctx.cfg_changed;
    return true;
}

#define STA_GOT_IP_BIT  BIT0
#define STA_FAIL_BIT    BIT1

static EventGroupHandle_t s_sta_ev = NULL;
static int s_sta_retries = 0;

static void sta_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI("kuro_sntp", "STA start -> connecting");
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        ESP_LOGW("kuro_sntp", "STA disconnected reason=%d retry=%d", ev ? (int)ev->reason : -1, s_sta_retries);
        if (s_sta_retries < 2) {
            s_sta_retries++;
            esp_wifi_connect();
        } else if (s_sta_ev) {
            xEventGroupSetBits(s_sta_ev, STA_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        if (s_sta_ev) xEventGroupSetBits(s_sta_ev, STA_GOT_IP_BIT);
    }
}

bool kuro_esp_wifi_sntp_sync(const kuro_settings_t *cfg, kuro_datetime_t *utc_out) {
    if (!cfg || !utc_out || cfg->wifi_ssid[0] == '\0') {
        ESP_LOGW("kuro_sntp", "Skip sync: empty SSID");
        return false;
    }
    wifi_netif_ensure_init();

    bool ok = false;
    s_sta_retries = 0;
    s_sta_ev = xEventGroupCreate();
    if (!s_sta_ev) return false;
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t werr = esp_wifi_init(&wcfg);
    if (werr != ESP_OK) {
        ESP_LOGE("kuro_sntp", "esp_wifi_init failed: %d", (int)werr);
        if (sta_netif) esp_netif_destroy_default_wifi(sta_netif);
        if (s_sta_ev) { vEventGroupDelete(s_sta_ev); s_sta_ev = NULL; }
        return false;
    }

    esp_event_handler_instance_t inst_wifi, inst_ip;
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &sta_event_handler, NULL, &inst_wifi);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &sta_event_handler, NULL, &inst_ip);

    wifi_config_t sta_cfg;
    memset(&sta_cfg, 0, sizeof(sta_cfg));
    size_t ssid_len = strlen(cfg->wifi_ssid);
    if (ssid_len > sizeof(sta_cfg.sta.ssid)) ssid_len = sizeof(sta_cfg.sta.ssid);
    memcpy(sta_cfg.sta.ssid, cfg->wifi_ssid, ssid_len);
    size_t pass_len = strlen(cfg->wifi_pass);
    if (pass_len > sizeof(sta_cfg.sta.password)) pass_len = sizeof(sta_cfg.sta.password);
    memcpy(sta_cfg.sta.password, cfg->wifi_pass, pass_len);
    sta_cfg.sta.threshold.authmode = (cfg->wifi_pass[0] != '\0') ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &sta_cfg);
    esp_wifi_start();

    /* Bounded 10s Wi-Fi connect + 10s SNTP sync = 20s total cap */
    EventBits_t bits = xEventGroupWaitBits(s_sta_ev, STA_GOT_IP_BIT | STA_FAIL_BIT,
                                           pdFALSE, pdFALSE, pdMS_TO_TICKS(10000));
    if (bits & STA_GOT_IP_BIT) {
        const char *srv = cfg->ntp_server[0] ? cfg->ntp_server : "pool.ntp.org";
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, srv);
        esp_sntp_init();
        for (int i = 0; i < 50; i++) { /* up to 10s */
            if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
                time_t now_t = 0;
                time(&now_t);
                struct tm g;
                gmtime_r(&now_t, &g);
                if (g.tm_year + 1900 >= 2025) {
                    utc_out->year   = g.tm_year + 1900;
                    utc_out->month  = g.tm_mon + 1;
                    utc_out->day    = g.tm_mday;
                    utc_out->hour   = g.tm_hour;
                    utc_out->minute = g.tm_min;
                    utc_out->second = g.tm_sec;
                    utc_out->valid  = true;
                    ok = true;
                    ESP_LOGI("kuro_sntp", "SNTP OK UTC=%04d-%02d-%02d %02d:%02d:%02d",
                             utc_out->year, utc_out->month, utc_out->day,
                             utc_out->hour, utc_out->minute, utc_out->second);
                } else {
                    ESP_LOGW("kuro_sntp", "SNTP completed but year=%d < 2025", g.tm_year + 1900);
                }
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        if (!ok) {
            ESP_LOGW("kuro_sntp", "SNTP timeout (10s)");
        }
        esp_sntp_stop();
    } else {
        ESP_LOGW("kuro_sntp", "Wi-Fi connect failed/timeout bits=0x%lx", (unsigned long)bits);
    }

    /* Immediately tear down Wi-Fi regardless of outcome */
    esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, inst_ip);
    esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, inst_wifi);
    esp_wifi_disconnect();
    esp_wifi_stop();
    esp_wifi_deinit();
    if (sta_netif) esp_netif_destroy_default_wifi(sta_netif);
    if (s_sta_ev) { vEventGroupDelete(s_sta_ev); s_sta_ev = NULL; }
    return ok;
}
#endif
