#include "board_hal.h"
/*
 * ESP-IDF 5.5.3 Board BSP Implementation for Waveshare ESP32-S3-Touch-ePaper-1.54 (SKU 34211) — V3.
 * Reference source: waveshareteam/ESP32-S3-ePaper-1.54 @ 16ab0e8d8caece4b5e2dbc108aa8b9512952d422
 *
 * [PENDING_P0_VERIFY] Pin map from schematic (confirm on real board in P0):
 *   VBAT_PWR=GPIO17(H), PWR_BTN=GPIO18(L), BOOT_BTN=GPIO0(L)
 *   EPD: CS=11, DC=10, SCK=12, MOSI=13, RST=9, BUSY=8, PWR=6(L)
 *   I2C0: SDA=47, SCL=48 (PCF85063=0x51 INT=GPIO5, SHTC3=0x70, FT6336=0x38 RST=7 INT=21)
 *   BAT_ADC=GPIO4 (ADC1_CH3, 200K/200K divider)
 *   GREEN_LED=GPIO3 (Active-Low assumed; [PENDING_P0_VERIFY] polarity, shell visibility & power)
 *   RED_CHG_LED: ETA6098 hardware controlled (do NOT modify)
 *   DISABLED: Audio_PWR=GPIO42(H)
 */
#ifdef ESP_PLATFORM
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/rtc_io.h"
#include "driver/spi_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "kuro_maint.h"
#include <string.h>

#define PIN_VBAT_CTRL   GPIO_NUM_17
#define PIN_PWR_BTN     GPIO_NUM_18
#define PIN_BOOT_BTN    GPIO_NUM_0
#define PIN_RTC_INT     GPIO_NUM_5
#define PIN_EPD_PWR     GPIO_NUM_6
#define PIN_EPD_BUSY    GPIO_NUM_8
#define PIN_EPD_RST     GPIO_NUM_9
#define PIN_EPD_DC      GPIO_NUM_10
#define PIN_EPD_CS      GPIO_NUM_11
#define PIN_EPD_SCK     GPIO_NUM_12
#define PIN_EPD_MOSI    GPIO_NUM_13
#define PIN_TP_RST      GPIO_NUM_7
#define PIN_TP_INT      GPIO_NUM_21
#define PIN_I2C_SDA     GPIO_NUM_47
#define PIN_I2C_SCL     GPIO_NUM_48
#define PIN_AUDIO_PWR   GPIO_NUM_42
#define PIN_PA_CTRL     GPIO_NUM_46
#define PIN_LED_G       GPIO_NUM_3

#define KURO_EPD_SPI_HOST       SPI2_HOST
#define KURO_EPD_SPI_HZ         (10 * 1000 * 1000) /* SSD1681 max 20MHz; 10MHz for margin */
#define KURO_EPD_FB_BYTES       5000
#define KURO_EPD_WIDTH          200
#define KURO_EPD_HEIGHT         200
#define KURO_EPD_BUSY_TIMEOUT_MS 5000U

#define KURO_I2C_PORT           I2C_NUM_0
#define KURO_I2C_HZ             400000
#define KURO_I2C_TIMEOUT_MS     100
#define KURO_ADDR_PCF85063      0x51
#define KURO_ADDR_SHTC3         0x70
#define KURO_ADDR_FT6336        0x38
#define KURO_ADDR_ES8311        0x18

#define KURO_BAT_ADC_UNIT       ADC_UNIT_1
#define KURO_BAT_ADC_CHAN       ADC_CHANNEL_3 /* GPIO4, 200K/200K 1% divider */

static RTC_DATA_ATTR bool s_epd_base_valid = false;
static RTC_DATA_ATTR bool s_audio_suspended = false;
static RTC_DATA_ATTR bool s_touch_hibernated = false;
static const uint8_t *s_epd_prev_fb = NULL;
static bool s_quiet_rtc_wake = false;

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static i2c_master_dev_handle_t s_dev_rtc = NULL;
static i2c_master_dev_handle_t s_dev_shtc3 = NULL;
static i2c_master_dev_handle_t s_dev_touch = NULL;
static i2c_master_dev_handle_t s_dev_es8311 = NULL;
static spi_device_handle_t s_epd_spi = NULL;

static kuro_err_t i2c_ensure_bus(void);
static kuro_err_t es8311_suspend_codec(void);

/* [PENDING_P0_VERIFY] Confirm active level on real board */
#define LED_G_ON_LEVEL  0
#define LED_G_OFF_LEVEL 1

kuro_err_t kuro_hal_power_init_early(void) {
    /*
     * GLITCH-FREE GPIO17 (VBAT_PWR) HANDOFF SEQUENCE (Audited in V3):
     * Step 1: Configure GPIO17 as OUTPUT and pre-drive output latch HIGH (1) BEFORE
     *         releasing rtc_gpio_hold_dis(), so the pad transitions seamlessly from
     *         RTC-held HIGH to active digital HIGH with zero low-glitch.
     */
    gpio_set_level(PIN_VBAT_CTRL, 1);
    gpio_set_direction(PIN_VBAT_CTRL, GPIO_MODE_OUTPUT);
    rtc_gpio_hold_dis(PIN_VBAT_CTRL);

    /* Same glitch-free handoff for EPD power control rail:
     * keep EPD3V3 ON (0) if s_epd_base_valid is true so SSD1681 0x26 RAM survives wake. */
    gpio_set_level(PIN_EPD_PWR, s_epd_base_valid ? 0 : 1);
    gpio_set_direction(PIN_EPD_PWR, GPIO_MODE_OUTPUT);
    rtc_gpio_hold_dis(PIN_EPD_PWR);

    /* Glitch-free handoff for FT6336 RST (keep HIGH so FT6336 stays in hibernate) */
    gpio_set_level(PIN_TP_RST, 1);
    gpio_set_direction(PIN_TP_RST, GPIO_MODE_OUTPUT);
    rtc_gpio_hold_dis(PIN_TP_RST);

    /* Configure physical buttons as inputs with internal pull-up (active LOW) */
    gpio_set_direction(PIN_PWR_BTN, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_PWR_BTN, GPIO_PULLUP_ONLY);
    gpio_set_direction(PIN_BOOT_BTN, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_BOOT_BTN, GPIO_PULLUP_ONLY);

    /* Keep PA disabled (GPIO46=0) and PAVCC rail ON (GPIO42=0) so suspended ES8311
     * never clamps shared I2C0 (GPIO47/48) LOW; release deep-sleep digital hold glitch-free. */
    gpio_set_level(PIN_PA_CTRL, 0);
    gpio_set_direction(PIN_PA_CTRL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AUDIO_PWR, 0);
    gpio_set_direction(PIN_AUDIO_PWR, GPIO_MODE_OUTPUT);
    gpio_hold_dis(PIN_AUDIO_PWR);
    gpio_deep_sleep_hold_dis();

    /* Keep Green LED OFF on wake */
    gpio_reset_pin(PIN_LED_G);
    gpio_set_level(PIN_LED_G, LED_G_OFF_LEVEL);
    gpio_set_direction(PIN_LED_G, GPIO_MODE_OUTPUT);
    return KURO_OK;
}

void kuro_hal_vbat_latch_set(bool on) {
    gpio_set_level(PIN_VBAT_CTRL, on ? 1 : 0);
    gpio_set_direction(PIN_VBAT_CTRL, GPIO_MODE_OUTPUT);
    rtc_gpio_hold_dis(PIN_VBAT_CTRL);
}

/* Keep NS4150B PA disabled while leaving PAVCC=0 so ES8311 stays suspended without I2C clamping */
void kuro_hal_audio_power_off(void) {
    gpio_set_level(PIN_PA_CTRL, 0);
    gpio_set_direction(PIN_PA_CTRL, GPIO_MODE_OUTPUT);
}

bool kuro_hal_pwr_btn_is_pressed(void)  { return gpio_get_level(PIN_PWR_BTN) == 0; }
bool kuro_hal_boot_btn_is_pressed(void) { return gpio_get_level(PIN_BOOT_BTN) == 0; }
void kuro_hal_delay_ms(uint32_t ms)     { vTaskDelay(pdMS_TO_TICKS(ms)); }

void kuro_hal_green_led_off(void) {
    gpio_set_level(PIN_LED_G, LED_G_OFF_LEVEL);
}

void kuro_hal_green_led_blink(uint8_t count, uint16_t pulse_ms) {
    if (count == 0 || pulse_ms == 0) {
        kuro_hal_green_led_off();
        return;
    }
    if (count > 2) count = 2;
    if (pulse_ms > 300) pulse_ms = 300;
    for (uint8_t i = 0; i < count; i++) {
        gpio_set_level(PIN_LED_G, LED_G_ON_LEVEL);
        vTaskDelay(pdMS_TO_TICKS(pulse_ms));
        gpio_set_level(PIN_LED_G, LED_G_OFF_LEVEL);
        if (i + 1 < count) {
            vTaskDelay(pdMS_TO_TICKS(150));
        }
    }
}

kuro_wake_reason_t kuro_hal_get_wake_reason(void) {
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    kuro_wake_reason_t reason = KURO_WAKE_COLD_BOOT;
    if (cause == ESP_SLEEP_WAKEUP_EXT1) {
        uint64_t mask = esp_sleep_get_ext1_wakeup_status();
        if (mask & (1ULL << PIN_BOOT_BTN)) reason = KURO_WAKE_BOOT_BTN;
        else if (mask & (1ULL << PIN_PWR_BTN)) reason = KURO_WAKE_PWR_BTN;
        else if (mask & (1ULL << PIN_RTC_INT)) reason = KURO_WAKE_RTC_ALARM;
    } else if (cause == ESP_SLEEP_WAKEUP_TIMER) {
        reason = KURO_WAKE_INTERNAL_TIMER;
    }
    s_quiet_rtc_wake = (reason == KURO_WAKE_RTC_ALARM || reason == KURO_WAKE_INTERNAL_TIMER);
    return reason;
}

void kuro_hal_enter_deep_sleep(uint32_t fallback_timer_sec, bool use_rtc_ext1, bool keep_epd_power_rail) {
    /* 1. Ensure PA & Green LED OFF and ES8311 suspended before sleep */
    kuro_hal_audio_power_off();
    kuro_hal_green_led_off();
    if (!s_audio_suspended && i2c_ensure_bus() == KURO_OK) {
        (void)es8311_suspend_codec();
    }

    /* 2. Configure wakeup sources (EXT1 ANY_LOW on BOOT + PWR + optional RTC_INT) */
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    uint64_t mask = (1ULL << PIN_BOOT_BTN) | (1ULL << PIN_PWR_BTN);
    if (use_rtc_ext1) {
        mask |= (1ULL << PIN_RTC_INT);
        rtc_gpio_pulldown_dis(PIN_RTC_INT);
        rtc_gpio_pullup_en(PIN_RTC_INT);
    } else if (fallback_timer_sec > 0) {
        esp_sleep_enable_timer_wakeup((uint64_t)fallback_timer_sec * 1000000ULL);
    }
    esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);

    /* 3. Hold critical RTC & digital pads cleanly across deep sleep */
    gpio_set_level(PIN_VBAT_CTRL, 1);
    rtc_gpio_hold_en(PIN_VBAT_CTRL);
    gpio_set_level(PIN_TP_RST, 1);
    gpio_set_direction(PIN_TP_RST, GPIO_MODE_OUTPUT);
    rtc_gpio_hold_en(PIN_TP_RST);
    if (keep_epd_power_rail) {
        gpio_set_level(PIN_EPD_PWR, 0);
        rtc_gpio_hold_en(PIN_EPD_PWR);
    } else {
        s_epd_base_valid = false;
        if (s_epd_spi != NULL) {
            gpio_set_level(PIN_EPD_CS, 0);
            gpio_set_level(PIN_EPD_DC, 0);
            gpio_set_level(PIN_EPD_RST, 0);
        }
        gpio_set_level(PIN_EPD_PWR, 1);
        rtc_gpio_hold_en(PIN_EPD_PWR);
    }
    gpio_set_level(PIN_PA_CTRL, 0);
    gpio_set_direction(PIN_PA_CTRL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AUDIO_PWR, 0);
    gpio_set_direction(PIN_AUDIO_PWR, GPIO_MODE_OUTPUT);
    gpio_hold_en(PIN_AUDIO_PWR);
    gpio_deep_sleep_hold_en();
    esp_deep_sleep_start();
}

void kuro_hal_safe_shutdown(bool rtc_keeps_time_on_hard_off) {
    s_epd_base_valid = false;
    kuro_hal_audio_power_off();
    kuro_hal_green_led_off();
    if (rtc_keeps_time_on_hard_off) {
        /* Hard power-off via VBAT latch drop (only when P0 confirms PCF85063 retains time) */
        kuro_hal_vbat_latch_set(false);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    /* Fallback: time-keeping ultra-low-power sleep waking ONLY on PWR button */
    if (!s_audio_suspended && i2c_ensure_bus() == KURO_OK) {
        (void)es8311_suspend_codec();
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_sleep_enable_ext1_wakeup_io(1ULL << PIN_PWR_BTN, ESP_EXT1_WAKEUP_ANY_LOW);
    gpio_set_level(PIN_VBAT_CTRL, 1);
    rtc_gpio_hold_en(PIN_VBAT_CTRL);
    gpio_set_level(PIN_TP_RST, 1);
    gpio_set_direction(PIN_TP_RST, GPIO_MODE_OUTPUT);
    rtc_gpio_hold_en(PIN_TP_RST);
    if (s_epd_spi != NULL) {
        gpio_set_level(PIN_EPD_CS, 0);
        gpio_set_level(PIN_EPD_DC, 0);
        gpio_set_level(PIN_EPD_RST, 0);
    }
    gpio_set_level(PIN_EPD_PWR, 1);
    rtc_gpio_hold_en(PIN_EPD_PWR);
    gpio_set_level(PIN_PA_CTRL, 0);
    gpio_set_direction(PIN_PA_CTRL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AUDIO_PWR, 0);
    gpio_set_direction(PIN_AUDIO_PWR, GPIO_MODE_OUTPUT);
    gpio_hold_en(PIN_AUDIO_PWR);
    gpio_deep_sleep_hold_en();
    esp_deep_sleep_start();
}

bool kuro_hal_settings_init_and_load(kuro_settings_t *cfg) {
    if (!kuro_settings_nvs_init()) {
        kuro_settings_set_defaults(cfg);
        ESP_LOGE("kuro_bsp", "NVS init failed -> defaults");
        return false;
    }
    return kuro_settings_load_nvs(cfg);
}

bool kuro_hal_settings_save(const kuro_settings_t *cfg) {
    return kuro_settings_save_nvs(cfg);
}

kuro_err_t kuro_hal_wifi_sntp_sync(const kuro_settings_t *cfg, kuro_datetime_t *utc_out) {
    return kuro_esp_wifi_sntp_sync(cfg, utc_out) ? KURO_OK : KURO_ERR_WIFI;
}

kuro_err_t kuro_hal_run_ap_portal(kuro_settings_t *cfg, const char *ssid, const char *pass, bool *cfg_changed_out) {
    kuro_ap_session_t sess;
    kuro_maint_init_session(&sess, esp_random());
    if (ssid && ssid[0]) snprintf(sess.ssid, sizeof(sess.ssid), "%s", ssid);
    if (pass && pass[0]) snprintf(sess.pass, sizeof(sess.pass), "%s", pass);
    return kuro_esp_run_ap_portal(cfg, &sess, cfg_changed_out) ? KURO_OK : KURO_ERR_WIFI;
}

/* ============================================================================
 * 1. Shared I2C0 Bus (SDA=GPIO47, SCL=GPIO48, PCF85063=0x51, SHTC3=0x70, FT6336=0x38)
 *    All timeouts bounded (100ms). No ESP_ERROR_CHECK aborts; returns kuro_err_t.
 * ============================================================================ */
static kuro_err_t i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                                const uint8_t *data, size_t len);

/* Official Espressif es8311_suspend() sequence: puts U10 ES8311 (0x18) into lowest-power
 * suspend while keeping PAVCC (GPIO42=0) powered so ESD diodes never clamp I2C0 LOW. */
static kuro_err_t es8311_suspend_codec(void) {
    if (s_i2c_bus == NULL) {
        return KURO_ERR_NOT_READY;
    }
    if (s_dev_es8311 == NULL) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = KURO_ADDR_ES8311,
            .scl_speed_hz = KURO_I2C_HZ,
        };
        if (i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_dev_es8311) != ESP_OK) {
            s_dev_es8311 = NULL;
            return KURO_ERR_I2C;
        }
    }
    static const uint8_t suspend_seq[][2] = {
        {0x32, 0x00}, {0x17, 0x00}, {0x0E, 0xFF}, {0x12, 0x02}, {0x14, 0x00},
        {0x0D, 0xFA}, {0x15, 0x00}, {0x02, 0x10}, {0x00, 0x00}, {0x00, 0x1F},
        {0x01, 0x30}, {0x01, 0x00}, {0x45, 0x00}, {0x0D, 0xFC}, {0x02, 0x00},
    };
    for (size_t i = 0U; i < sizeof(suspend_seq) / sizeof(suspend_seq[0]); i++) {
        kuro_err_t err = i2c_write_reg(s_dev_es8311, suspend_seq[i][0], &suspend_seq[i][1], 1U);
        if (err != KURO_OK) {
            ESP_LOGW("kuro_bsp", "ES8311 suspend failed at reg 0x%02X", suspend_seq[i][0]);
            return err;
        }
    }
    s_audio_suspended = true;
    ESP_LOGI("kuro_bsp", "ES8311 suspend OK");
    return KURO_OK;
}

static kuro_err_t i2c_ensure_bus(void) {
    if (s_i2c_bus != NULL) {
        return KURO_OK;
    }
    /* On SKU 34211, ES8311 shares I2C0 (GPIO47/48) and clamps SDA/SCL LOW via ESD diodes
     * when PAVCC is cut (GPIO42=1). Keep PAVCC ON (0) and suspend ES8311 once across sleep. */
    gpio_set_level(PIN_PA_CTRL, 0);
    gpio_set_level(PIN_AUDIO_PWR, 0);
    if (!s_audio_suspended) {
        vTaskDelay(pdMS_TO_TICKS(15));
    }

    /* Recover any stuck I2C slave holding SDA LOW before starting the peripheral */
    gpio_set_direction(PIN_I2C_SDA, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_I2C_SDA, GPIO_PULLUP_ONLY);
    if (gpio_get_level(PIN_I2C_SDA) == 0) {
        gpio_set_level(PIN_I2C_SCL, 1);
        gpio_set_direction(PIN_I2C_SCL, GPIO_MODE_OUTPUT_OD);
        gpio_set_pull_mode(PIN_I2C_SCL, GPIO_PULLUP_ONLY);
        for (int i = 0; i < 9 && gpio_get_level(PIN_I2C_SDA) == 0; i++) {
            gpio_set_level(PIN_I2C_SCL, 0);
            esp_rom_delay_us(10);
            gpio_set_level(PIN_I2C_SCL, 1);
            esp_rom_delay_us(10);
        }
    }

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = KURO_I2C_PORT,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = { .enable_internal_pullup = true },
    };
    if (i2c_new_master_bus(&bus_cfg, &s_i2c_bus) != ESP_OK) {
        s_i2c_bus = NULL;
        ESP_LOGE("kuro_bsp", "i2c_new_master_bus failed");
        return KURO_ERR_I2C;
    }
    if (!s_audio_suspended) {
        ESP_LOGI("kuro_bsp", "I2C0 probe: 0x51(RTC)=%s 0x70(SHTC3)=%s 0x38(FT6336)=%s 0x18(ES8311)=%s",
                 i2c_master_probe(s_i2c_bus, KURO_ADDR_PCF85063, 50) == ESP_OK ? "ACK" : "ERR",
                 i2c_master_probe(s_i2c_bus, KURO_ADDR_SHTC3, 50) == ESP_OK ? "ACK" : "ERR",
                 i2c_master_probe(s_i2c_bus, KURO_ADDR_FT6336, 50) == ESP_OK ? "ACK" : "ERR",
                 i2c_master_probe(s_i2c_bus, KURO_ADDR_ES8311, 50) == ESP_OK ? "ACK" : "ERR");
        (void)es8311_suspend_codec();
    }
    return KURO_OK;
}

static kuro_err_t i2c_ensure_dev(uint8_t addr, i2c_master_dev_handle_t *out) {
    if (*out != NULL) {
        return KURO_OK;
    }
    kuro_err_t err = i2c_ensure_bus();
    if (err != KURO_OK) {
        return err;
    }
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = KURO_I2C_HZ,
    };
    if (i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, out) != ESP_OK) {
        *out = NULL;
        return KURO_ERR_I2C;
    }
    return KURO_OK;
}

static kuro_err_t i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                                const uint8_t *data, size_t len) {
    if (len > 16U) {
        return KURO_ERR_INVALID_ARG;
    }
    uint8_t buf[17];
    buf[0] = reg;
    if (len > 0U && data != NULL) {
        memcpy(&buf[1], data, len);
    }
    return (i2c_master_transmit(dev, buf, len + 1U, KURO_I2C_TIMEOUT_MS) == ESP_OK)
           ? KURO_OK : KURO_ERR_I2C;
}

static kuro_err_t i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                               uint8_t *data, size_t len) {
    return (i2c_master_transmit_receive(dev, &reg, 1U, data, len, KURO_I2C_TIMEOUT_MS) == ESP_OK)
           ? KURO_OK : KURO_ERR_I2C;
}

/* ============================================================================
 * 2. EPD 200x200 SPI Driver (SSD1681 compatible)
 *    LUTs matched to waveshareteam/ESP32-S3-ePaper-1.54 @ 16ab0e8d.
 *    Bounded BUSY timeout mandatory (5000ms). SPI clock 10MHz.
 *    FB polarity: 1=white, 0=black, MSB-first, stride=25 (matches SSD1681 1:1).
 * ============================================================================ */
static uint8_t s_epd_tx_chunk[500]; /* Internal DRAM bounce buffer (safe from RTC_SLOW_MEM/Flash) */

static const uint8_t s_wf_full_1in54[159] = {
    0x80,0x48,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x40,0x48,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x80,0x48,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x40,0x48,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0A,
    0x00,0x00,0x00,0x00,0x00,0x00,0x08,0x01,0x00,0x08,0x01,0x00,0x02,
    0x0A,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x22,0x22,0x22,0x22,0x00,
    0x00,0x00,0x22,0x17,0x41,0x00,0x32,0x20
};

static const uint8_t s_wf_partial_1in54[159] = {
    0x00,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x80,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x40,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x22,0x22,0x22,0x22,0x22,0x22,0x00,0x00,0x00,0x02,
    0x17,0x41,0xB0,0x32,0x28
};

static kuro_err_t epd_ensure_bus(void) {
    /* Power EPD3V3 rail ON (Active-Low via Q2 AO3401) */
    gpio_set_level(PIN_EPD_PWR, 0);
    if (s_epd_spi != NULL) {
        return KURO_OK;
    }
    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << PIN_EPD_RST) | (1ULL << PIN_EPD_DC) | (1ULL << PIN_EPD_CS),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&out_cfg) != ESP_OK) {
        return KURO_ERR_NOT_READY;
    }
    gpio_set_level(PIN_EPD_CS, 1);
    gpio_set_level(PIN_EPD_DC, 1);
    gpio_set_level(PIN_EPD_RST, 1);

    gpio_config_t busy_cfg = {
        .pin_bit_mask = (1ULL << PIN_EPD_BUSY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&busy_cfg) != ESP_OK) {
        return KURO_ERR_NOT_READY;
    }

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_EPD_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_EPD_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof(s_epd_tx_chunk),
    };
    esp_err_t ret = spi_bus_initialize(KURO_EPD_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return KURO_ERR_NOT_READY;
    }
    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = KURO_EPD_SPI_HZ,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 4,
    };
    if (spi_bus_add_device(KURO_EPD_SPI_HOST, &dev_cfg, &s_epd_spi) != ESP_OK) {
        s_epd_spi = NULL;
        return KURO_ERR_NOT_READY;
    }
    if (!s_epd_base_valid) {
        esp_rom_delay_us(5000);
    }
    return KURO_OK;
}

static kuro_err_t epd_spi_write(bool is_data, const uint8_t *src, size_t len) {
    if (s_epd_spi == NULL) {
        return KURO_ERR_NOT_READY;
    }
    gpio_set_level(PIN_EPD_DC, is_data ? 1 : 0);
    gpio_set_level(PIN_EPD_CS, 0);
    size_t offset = 0U;
    kuro_err_t res = KURO_OK;
    while (offset < len) {
        size_t chunk = len - offset;
        if (chunk > sizeof(s_epd_tx_chunk)) {
            chunk = sizeof(s_epd_tx_chunk);
        }
        memcpy(s_epd_tx_chunk, src + offset, chunk);
        spi_transaction_t t;
        memset(&t, 0, sizeof(t));
        t.length = chunk * 8U;
        t.tx_buffer = s_epd_tx_chunk;
        if (spi_device_polling_transmit(s_epd_spi, &t) != ESP_OK) {
            res = KURO_ERR_TIMEOUT;
            break;
        }
        offset += chunk;
    }
    gpio_set_level(PIN_EPD_CS, 1);
    return res;
}

static kuro_err_t epd_cmd(uint8_t c) { return epd_spi_write(false, &c, 1U); }
static kuro_err_t epd_data(uint8_t d) { return epd_spi_write(true, &d, 1U); }

static kuro_err_t epd_wait_busy(uint32_t timeout_ms) {
    int64_t deadline_us = esp_timer_get_time() + ((int64_t)timeout_ms * 1000LL);
    while (gpio_get_level(PIN_EPD_BUSY) == 1) {
        if (esp_timer_get_time() >= deadline_us) {
            return KURO_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return KURO_OK;
}

static void epd_hw_reset(void) {
    gpio_set_level(PIN_EPD_RST, 1);
    esp_rom_delay_us(2000);
    gpio_set_level(PIN_EPD_RST, 0);
    esp_rom_delay_us(3000);
    gpio_set_level(PIN_EPD_RST, 1);
    esp_rom_delay_us(5000);
}

static kuro_err_t epd_set_full_window_and_cursor(void) {
    kuro_err_t err;
    uint8_t xwin[2] = { 0x00, (uint8_t)((KURO_EPD_WIDTH - 1) >> 3) };
    uint8_t ywin[4] = {
        (uint8_t)((KURO_EPD_HEIGHT - 1) & 0xFF),
        (uint8_t)(((KURO_EPD_HEIGHT - 1) >> 8) & 0xFF),
        0x00, 0x00
    };
    uint8_t ycur[2] = {
        (uint8_t)((KURO_EPD_HEIGHT - 1) & 0xFF),
        (uint8_t)(((KURO_EPD_HEIGHT - 1) >> 8) & 0xFF)
    };
    if ((err = epd_cmd(0x01)) != KURO_OK) return err;
    const uint8_t drv[3] = { 0xC7, 0x00, 0x01 };
    if ((err = epd_spi_write(true, drv, sizeof(drv))) != KURO_OK) return err;
    if ((err = epd_cmd(0x11)) != KURO_OK) return err;
    if ((err = epd_data(0x01)) != KURO_OK) return err;
    if ((err = epd_cmd(0x44)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, xwin, sizeof(xwin))) != KURO_OK) return err;
    if ((err = epd_cmd(0x45)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, ywin, sizeof(ywin))) != KURO_OK) return err;
    if ((err = epd_cmd(0x4E)) != KURO_OK) return err;
    if ((err = epd_data(0x00)) != KURO_OK) return err;
    if ((err = epd_cmd(0x4F)) != KURO_OK) return err;
    return epd_spi_write(true, ycur, sizeof(ycur));
}

static kuro_err_t epd_set_lut(const uint8_t lut[159]) {
    kuro_err_t err;
    if ((err = epd_cmd(0x32)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, lut, 153U)) != KURO_OK) return err;
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
    if ((err = epd_cmd(0x3F)) != KURO_OK) return err;
    if ((err = epd_data(lut[153])) != KURO_OK) return err;
    if ((err = epd_cmd(0x03)) != KURO_OK) return err;
    if ((err = epd_data(lut[154])) != KURO_OK) return err;
    if ((err = epd_cmd(0x04)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, &lut[155], 3U)) != KURO_OK) return err;
    if ((err = epd_cmd(0x2C)) != KURO_OK) return err;
    return epd_data(lut[158]);
}

kuro_err_t kuro_hal_epd_init_full(void) {
    kuro_err_t err = epd_ensure_bus();
    if (err != KURO_OK) return err;
    epd_hw_reset();
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
    if ((err = epd_cmd(0x12)) != KURO_OK) return err; /* SWRESET */
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
    if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
    if ((err = epd_cmd(0x3C)) != KURO_OK) return err;
    if ((err = epd_data(0x01)) != KURO_OK) return err;
    if ((err = epd_cmd(0x18)) != KURO_OK) return err;
    if ((err = epd_data(0x80)) != KURO_OK) return err;
    if ((err = epd_cmd(0x22)) != KURO_OK) return err;
    if ((err = epd_data(0xB1)) != KURO_OK) return err;
    if ((err = epd_cmd(0x20)) != KURO_OK) return err;
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
    return epd_set_lut(s_wf_full_1in54);
}

void kuro_hal_epd_set_prev_fb(const uint8_t prev_fb[5000]) {
    s_epd_prev_fb = prev_fb;
}

kuro_err_t kuro_hal_epd_init_partial(void) {
    /* Cold partial refresh path: when EPD3V3 was cut during deep sleep, reload SSD1681
     * 0x26 old-frame SRAM from RTC_SLOW_MEM last_fb->buf (~4ms at 10MHz SPI). */
    bool need_cold_reload = !s_epd_base_valid;
    if (need_cold_reload && s_epd_prev_fb == NULL) {
        return KURO_ERR_NOT_READY;
    }
    kuro_err_t err = epd_ensure_bus();
    if (err != KURO_OK) return err;
    epd_hw_reset();
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
    if (need_cold_reload) {
        if ((err = epd_cmd(0x12)) != KURO_OK) return err; /* SWRESET */
        if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
        if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
        if ((err = epd_cmd(0x3C)) != KURO_OK) return err;
        if ((err = epd_data(0x01)) != KURO_OK) return err;
        if ((err = epd_cmd(0x18)) != KURO_OK) return err;
        if ((err = epd_data(0x80)) != KURO_OK) return err;
        if ((err = epd_cmd(0x22)) != KURO_OK) return err;
        if ((err = epd_data(0xB1)) != KURO_OK) return err;
        if ((err = epd_cmd(0x20)) != KURO_OK) return err;
        if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
        if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
        if ((err = epd_cmd(0x26)) != KURO_OK) return err;
        if ((err = epd_spi_write(true, s_epd_prev_fb, KURO_EPD_FB_BYTES)) != KURO_OK) return err;
    }
    if ((err = epd_set_lut(s_wf_partial_1in54)) != KURO_OK) return err;
    static const uint8_t ping_pong[10] = {
        0x00,0x00,0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x00
    };
    if ((err = epd_cmd(0x37)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, ping_pong, sizeof(ping_pong))) != KURO_OK) return err;
    if ((err = epd_cmd(0x3C)) != KURO_OK) return err;
    if ((err = epd_data(0x80)) != KURO_OK) return err;
    if ((err = epd_cmd(0x22)) != KURO_OK) return err;
    if ((err = epd_data(0xC0)) != KURO_OK) return err;
    if ((err = epd_cmd(0x20)) != KURO_OK) return err;
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) return err;
    if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
    s_epd_base_valid = true;
    return KURO_OK;
}

kuro_err_t kuro_hal_epd_refresh_full(const uint8_t fb[5000]) {
    if (!fb) return KURO_ERR_INVALID_ARG;
    kuro_err_t err;
    if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
    if ((err = epd_cmd(0x24)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, fb, KURO_EPD_FB_BYTES)) != KURO_OK) return err;
    /* Seed 0x26 base RAM as well so subsequent partial refresh works when EPD3V3 stays on */
    if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
    if ((err = epd_cmd(0x26)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, fb, KURO_EPD_FB_BYTES)) != KURO_OK) return err;
    if ((err = epd_cmd(0x22)) != KURO_OK) return err;
    if ((err = epd_data(0xC7)) != KURO_OK) return err;
    if ((err = epd_cmd(0x20)) != KURO_OK) return err;
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) {
        ESP_LOGE("kuro_bsp", "EPD full refresh BUSY timeout");
        return err;
    }
    s_epd_base_valid = true;
    ESP_LOGI("kuro_bsp", "EPD full refresh OK");
    return KURO_OK;
}

kuro_err_t kuro_hal_epd_refresh_partial_rect(const uint8_t fb[5000], int x, int y, int w, int h) {
    if (!fb || x < 0 || y < 0 || w <= 0 || h <= 0 || x >= KURO_EPD_WIDTH || y >= KURO_EPD_HEIGHT) {
        return KURO_ERR_INVALID_ARG;
    }
    if (!s_epd_base_valid) {
        return KURO_ERR_NOT_READY;
    }
    /* Full 5000B SPI write at 10MHz takes ~4ms and prevents Y-order/alignment clipping bugs;
     * SSD1681 partial LUT (0xCF) drives only pixels that changed relative to 0x26 base RAM. */
    kuro_err_t err;
    if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
    if ((err = epd_cmd(0x24)) != KURO_OK) return err;
    if ((err = epd_spi_write(true, fb, KURO_EPD_FB_BYTES)) != KURO_OK) return err;
    if ((err = epd_cmd(0x22)) != KURO_OK) return err;
    if ((err = epd_data(0xCF)) != KURO_OK) return err;
    if ((err = epd_cmd(0x20)) != KURO_OK) return err;
    if ((err = epd_wait_busy(KURO_EPD_BUSY_TIMEOUT_MS)) != KURO_OK) {
        ESP_LOGE("kuro_bsp", "EPD partial refresh BUSY timeout");
        return err;
    }
    /* Sync 0x26 base RAM with the newly displayed frame for the next partial cycle */
    if ((err = epd_set_full_window_and_cursor()) != KURO_OK) return err;
    if ((err = epd_cmd(0x26)) != KURO_OK) return err;
    err = epd_spi_write(true, fb, KURO_EPD_FB_BYTES);
    if (err == KURO_OK && !s_quiet_rtc_wake) {
        ESP_LOGI("kuro_bsp", "EPD partial refresh OK");
    }
    return err;
}

kuro_err_t kuro_hal_epd_sleep(void) {
    s_epd_prev_fb = NULL;
    if (s_epd_spi == NULL) {
        gpio_set_level(PIN_EPD_PWR, 1);
        s_epd_base_valid = false;
        return KURO_OK;
    }
    kuro_err_t err;
    if ((err = epd_cmd(0x10)) != KURO_OK) return err;
    if ((err = epd_data(0x01)) != KURO_OK) return err;
    esp_rom_delay_us(2000);
    return KURO_OK;
}

/* ============================================================================
 * 3. PCF85063ATL I2C RTC Driver (addr=0x51, INT=GPIO5 active-low open-drain)
 *    Always stores UTC. CTRL2 bits: 7=AIE, 6=AF, 5=MI, 4=HMI, 3=TF, 2:0=COF(111=OFF).
 * ============================================================================ */
static inline uint8_t dec2bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

static bool bcd2dec_checked(uint8_t b, int *out) {
    uint8_t hi = (uint8_t)((b >> 4) & 0x0FU);
    uint8_t lo = (uint8_t)(b & 0x0FU);
    if (hi > 9U || lo > 9U) return false;
    *out = (int)(hi * 10U + lo);
    return true;
}

kuro_err_t kuro_hal_rtc_read_utc(kuro_datetime_t *u) {
    if (!u) return KURO_ERR_INVALID_ARG;
    memset(u, 0, sizeof(*u));
    kuro_err_t err = i2c_ensure_dev(KURO_ADDR_PCF85063, &s_dev_rtc);
    if (err != KURO_OK) return err;
    uint8_t raw[7];
    if ((err = i2c_read_reg(s_dev_rtc, 0x04, raw, sizeof(raw))) != KURO_OK) {
        return err;
    }
    bool os_flag = (raw[0] & 0x80U) != 0U;
    int sec = 0, min = 0, hour = 0, day = 0, mon = 0, yr2 = 0;
    if (!bcd2dec_checked((uint8_t)(raw[0] & 0x7FU), &sec) ||
        !bcd2dec_checked((uint8_t)(raw[1] & 0x7FU), &min) ||
        !bcd2dec_checked((uint8_t)(raw[2] & 0x3FU), &hour) ||
        !bcd2dec_checked((uint8_t)(raw[3] & 0x3FU), &day) ||
        !bcd2dec_checked((uint8_t)(raw[5] & 0x1FU), &mon) ||
        !bcd2dec_checked(raw[6], &yr2)) {
        return KURO_ERR_I2C;
    }
    int year = 2000 + yr2;
    if (mon < 1 || mon > 12 || day < 1 || day > kuro_days_in_month(year, mon) ||
        hour < 0 || hour > 23 || min < 0 || min > 59 || sec < 0 || sec > 59) {
        u->valid = false;
        return KURO_OK;
    }
    u->year = year;
    u->month = mon;
    u->day = day;
    u->hour = hour;
    u->minute = min;
    u->second = sec;
    u->valid = (!os_flag && year >= 2025);
    if (!s_quiet_rtc_wake) {
        ESP_LOGI("kuro_bsp", "RTC UTC: %04d-%02d-%02d %02d:%02d:%02d os=%d valid=%d",
                 u->year, u->month, u->day, u->hour, u->minute, u->second, os_flag ? 1 : 0, u->valid ? 1 : 0);
    }
    return KURO_OK;
}

kuro_err_t kuro_hal_rtc_write_utc(const kuro_datetime_t *u) {
    if (!u || u->year < 2000 || u->year > 2099 ||
        u->month < 1 || u->month > 12 ||
        u->day < 1 || u->day > kuro_days_in_month(u->year, u->month) ||
        u->hour < 0 || u->hour > 23 || u->minute < 0 || u->minute > 59 ||
        u->second < 0 || u->second > 59) {
        return KURO_ERR_INVALID_ARG;
    }
    kuro_err_t err = i2c_ensure_dev(KURO_ADDR_PCF85063, &s_dev_rtc);
    if (err != KURO_OK) return err;
    /* Ensure normal running 24h mode in CTRL1 (0x00); preserve CAP_SEL bit 0 */
    uint8_t ctrl1 = 0U;
    if ((err = i2c_read_reg(s_dev_rtc, 0x00, &ctrl1, 1U)) != KURO_OK) return err;
    ctrl1 = (uint8_t)(ctrl1 & 0x01U);
    if ((err = i2c_write_reg(s_dev_rtc, 0x00, &ctrl1, 1U)) != KURO_OK) return err;

    int wday_sun0 = (kuro_weekday_monday0(u->year, u->month, u->day) + 1) % 7;
    uint8_t raw[7] = {
        (uint8_t)(dec2bcd(u->second) & 0x7FU), /* Clears OS flag (bit 7) */
        dec2bcd(u->minute),
        dec2bcd(u->hour),
        dec2bcd(u->day),
        (uint8_t)(wday_sun0 & 0x07U),
        dec2bcd(u->month),
        dec2bcd(u->year - 2000),
    };
    kuro_err_t werr = i2c_write_reg(s_dev_rtc, 0x04, raw, sizeof(raw));
    ESP_LOGI("kuro_bsp", "RTC WRITE UTC %04d-%02d-%02d %02d:%02d:%02d -> %s",
             u->year, u->month, u->day, u->hour, u->minute, u->second,
             werr == KURO_OK ? "OK" : "ERR");
    return werr;
}

kuro_err_t kuro_hal_rtc_clear_alarm_and_check_int(bool *low) {
    if (!low) return KURO_ERR_INVALID_ARG;
    *low = false;
    gpio_set_direction(PIN_RTC_INT, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_RTC_INT, GPIO_PULLUP_ONLY);
    kuro_err_t err = i2c_ensure_dev(KURO_ADDR_PCF85063, &s_dev_rtc);
    if (err != KURO_OK) return err;
    /* Clear AIE/AF/MI/HMI/TF, keep COF=111 (CLKOUT disabled for lowest power) */
    uint8_t ctrl2 = 0x07U;
    if ((err = i2c_write_reg(s_dev_rtc, 0x01, &ctrl2, 1U)) != KURO_OK) return err;
    *low = (gpio_get_level(PIN_RTC_INT) == 0);
    return KURO_OK;
}

kuro_err_t kuro_hal_rtc_set_alarm_after_sec(uint32_t s) {
    if (s == 0U) s = 1U;
    if (s > 27U * 86400U) {
        return KURO_ERR_INVALID_ARG;
    }
    kuro_datetime_t now_utc;
    kuro_err_t err = kuro_hal_rtc_read_utc(&now_utc);
    if (err != KURO_OK) return err;
    if (!now_utc.valid) return KURO_ERR_NOT_READY;

    int64_t target_epoch = kuro_datetime_to_epoch(&now_utc) + (int64_t)s;
    kuro_datetime_t tgt;
    kuro_epoch_to_datetime(target_epoch, &tgt);

    /* Write all 5 alarm regs 0x0B..0x0F (enable S/M/H/D, disable weekday=0x80) */
    uint8_t alarm[5] = {
        (uint8_t)(dec2bcd(tgt.second) & 0x7FU),
        (uint8_t)(dec2bcd(tgt.minute) & 0x7FU),
        (uint8_t)(dec2bcd(tgt.hour) & 0x7FU),
        (uint8_t)(dec2bcd(tgt.day) & 0x7FU),
        0x80U,
    };
    if ((err = i2c_write_reg(s_dev_rtc, 0x0B, alarm, sizeof(alarm))) != KURO_OK) return err;
    /* Enable AIE (bit 7), clear AF (bit 6) and TF (bit 3), keep COF=111 */
    uint8_t ctrl2 = 0x87U;
    return i2c_write_reg(s_dev_rtc, 0x01, &ctrl2, 1U);
}

/* ============================================================================
 * 4. SHTC3 I2C Temp/Humidity Driver (addr=0x70, powered directly from 3V3)
 *    Returns raw datasheet values (no hardcoded -4C offset; user offset lives in NVS).
 * ============================================================================ */
static uint8_t shtc3_crc8(const uint8_t *data, size_t len) {
    uint8_t crc = 0xFFU;
    for (size_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0x31U) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

kuro_err_t kuro_hal_shtc3_read(int16_t *t, uint16_t *h) {
    if (!t || !h) return KURO_ERR_INVALID_ARG;
    kuro_err_t err = i2c_ensure_dev(KURO_ADDR_SHTC3, &s_dev_shtc3);
    if (err != KURO_OK) return err;

    static const uint8_t cmd_wake[2]  = { 0x35, 0x17 };
    static const uint8_t cmd_meas[2]  = { 0x78, 0x66 }; /* T first, no clock stretching */
    static const uint8_t cmd_sleep[2] = { 0xB0, 0x98 };

    if (i2c_master_transmit(s_dev_shtc3, cmd_wake, 2U, KURO_I2C_TIMEOUT_MS) != ESP_OK) {
        ESP_LOGW("kuro_bsp", "SHTC3 wakeup TX failed");
        return KURO_ERR_I2C;
    }
    /* CONFIG_FREERTOS_HZ=100 rounds pdMS_TO_TICKS(2) to 0! Use us delay (>240us datasheet max). */
    esp_rom_delay_us(1000);

    kuro_err_t res = KURO_OK;
    uint8_t raw[6] = {0};
    if (i2c_master_transmit(s_dev_shtc3, cmd_meas, 2U, KURO_I2C_TIMEOUT_MS) != ESP_OK) {
        ESP_LOGW("kuro_bsp", "SHTC3 meas TX failed");
        res = KURO_ERR_I2C;
    } else {
        vTaskDelay(pdMS_TO_TICKS(30)); /* >=20ms even with 10ms tick rounding (max 12.1ms) */
        if (i2c_master_receive(s_dev_shtc3, raw, sizeof(raw), KURO_I2C_TIMEOUT_MS) != ESP_OK) {
            ESP_LOGW("kuro_bsp", "SHTC3 meas RX failed");
            res = KURO_ERR_I2C;
        } else if (shtc3_crc8(&raw[0], 2U) != raw[2] || shtc3_crc8(&raw[3], 2U) != raw[5]) {
            ESP_LOGW("kuro_bsp", "SHTC3 CRC mismatch");
            res = KURO_ERR_I2C;
        } else {
            uint16_t rt = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
            uint16_t rh = (uint16_t)(((uint16_t)raw[3] << 8) | raw[4]);
            int32_t t_x10 = ((1750 * (int32_t)rt + 32768) / 65536) - 450;
            int32_t rh_x10 = (1000 * (int32_t)rh + 32768) / 65536;
            if (rh_x10 < 0) rh_x10 = 0;
            if (rh_x10 > 1000) rh_x10 = 1000;
            *t = (int16_t)t_x10;
            *h = (uint16_t)rh_x10;
            ESP_LOGI("kuro_bsp", "SHTC3: T=%d.%dC RH=%u.%u%%",
                     *t / 10, (*t < 0 ? -*t : *t) % 10, *h / 10, *h % 10);
        }
    }
    /* Always return SHTC3 to sleep mode */
    (void)i2c_master_transmit(s_dev_shtc3, cmd_sleep, 2U, KURO_I2C_TIMEOUT_MS);
    return res;
}

/* ============================================================================
 * 5. Battery ADC Driver (GPIO4 = ADC1_CH3, R21/R38 = 200K/200K 1% divider)
 *    [PENDING_P0_VERIFY]: Calibrate piecewise LiPo % curve on real battery.
 * ============================================================================ */
static adc_oneshot_unit_handle_t s_adc_handle = NULL;
static adc_cali_handle_t s_adc_cali = NULL;

static kuro_err_t bat_adc_ensure_init(void) {
    if (s_adc_handle != NULL) {
        return KURO_OK;
    }
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = KURO_BAT_ADC_UNIT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    if (adc_oneshot_new_unit(&unit_cfg, &s_adc_handle) != ESP_OK) {
        s_adc_handle = NULL;
        return KURO_ERR_NOT_READY;
    }
    adc_oneshot_chan_cfg_t ch_cfg = {
        .bitwidth = ADC_BITWIDTH_12,
        .atten = ADC_ATTEN_DB_12,
    };
    if (adc_oneshot_config_channel(s_adc_handle, KURO_BAT_ADC_CHAN, &ch_cfg) != ESP_OK) {
        adc_oneshot_del_unit(s_adc_handle);
        s_adc_handle = NULL;
        return KURO_ERR_NOT_READY;
    }
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = KURO_BAT_ADC_UNIT,
        .chan = KURO_BAT_ADC_CHAN,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_adc_cali) != ESP_OK) {
        s_adc_cali = NULL; /* Fallback to linear approximation below */
    }
    return KURO_OK;
}

static uint8_t lipo_mv_to_pct(uint16_t mv) {
    static const uint16_t lut_mv[]  = { 3300, 3350, 3500, 3650, 3730, 3800, 3880, 3960, 4060, 4150 };
    static const uint8_t  lut_pct[] = {    0,    3,   10,   20,   35,   50,   65,   80,   92,  100 };
    const size_t n = sizeof(lut_mv) / sizeof(lut_mv[0]);
    if (mv <= lut_mv[0]) return 0U;
    if (mv >= lut_mv[n - 1U]) return 100U;
    for (size_t i = 0U; i + 1U < n; i++) {
        if (mv <= lut_mv[i + 1U]) {
            uint32_t span_mv = (uint32_t)(lut_mv[i + 1U] - lut_mv[i]);
            uint32_t span_pct = (uint32_t)(lut_pct[i + 1U] - lut_pct[i]);
            uint32_t num = (uint32_t)(mv - lut_mv[i]) * span_pct;
            return (uint8_t)(lut_pct[i] + (num + span_mv / 2U) / span_mv);
        }
    }
    return 100U;
}

kuro_err_t kuro_hal_battery_read(uint16_t *mv, uint8_t *pct) {
    if (!mv || !pct) return KURO_ERR_INVALID_ARG;
    kuro_err_t err = bat_adc_ensure_init();
    if (err != KURO_OK) return err;

    int dummy = 0;
    (void)adc_oneshot_read(s_adc_handle, KURO_BAT_ADC_CHAN, &dummy);

    int32_t raw_sum = 0;
    for (int i = 0; i < 8; i++) {
        int sample = 0;
        if (adc_oneshot_read(s_adc_handle, KURO_BAT_ADC_CHAN, &sample) != ESP_OK) {
            return KURO_ERR_NOT_READY;
        }
        raw_sum += sample;
    }
    int avg_raw = (int)((raw_sum + 4) / 8);
    int pin_mv = 0;
    if (s_adc_cali != NULL && adc_cali_raw_to_voltage(s_adc_cali, avg_raw, &pin_mv) == ESP_OK) {
        /* calibrated pin mV */
    } else {
        pin_mv = (avg_raw * 3100 + 2047) / 4095;
    }
    int32_t vbat_mv = (int32_t)pin_mv * 2; /* 200K/200K divider */
    if (vbat_mv < 0) vbat_mv = 0;
    if (vbat_mv > 65535) vbat_mv = 65535;
    *mv = (uint16_t)vbat_mv;
    *pct = lipo_mv_to_pct(*mv);
    ESP_LOGI("kuro_bsp", "BAT ADC: raw=%d pin=%dmV vbat=%umV est=%u%%", avg_raw, pin_mv, *mv, *pct);
    return KURO_OK;
}

/* ============================================================================
 * 6. FT6336 I2C Capacitive Touch Driver (addr=0x38, RST=GPIO7, INT=GPIO21, 3V3)
 *    Active ONLY during physical button-triggered window; hibernate in sleep.
 * ============================================================================ */
static bool s_touch_pins_ready = false;
static bool s_touch_awake = false;

static void touch_pins_init(void) {
    if (s_touch_pins_ready) return;
    gpio_config_t rst_cfg = {
        .pin_bit_mask = (1ULL << PIN_TP_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&rst_cfg);
    gpio_set_level(PIN_TP_RST, 1);

    gpio_config_t int_cfg = {
        .pin_bit_mask = (1ULL << PIN_TP_INT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&int_cfg);
    s_touch_pins_ready = true;
}

kuro_err_t kuro_hal_touch_sleep(void) {
    touch_pins_init();
    s_touch_awake = false;
    gpio_set_level(PIN_TP_RST, 1);
    if (s_touch_hibernated) {
        return KURO_OK;
    }
    kuro_err_t err = i2c_ensure_dev(KURO_ADDR_FT6336, &s_dev_touch);
    if (err != KURO_OK) return err;
    uint8_t pwr_hibernate = 0x03U; /* G_MODE/PMODE=Hibernate (~3-5uA) */
    err = i2c_write_reg(s_dev_touch, 0xA5, &pwr_hibernate, 1U);
    if (err == KURO_OK) {
        s_touch_hibernated = true;
    }
    return err;
}

kuro_err_t kuro_hal_touch_wake(void) {
    touch_pins_init();
    s_touch_awake = false;
    s_touch_hibernated = false;
    kuro_err_t err = i2c_ensure_dev(KURO_ADDR_FT6336, &s_dev_touch);
    if (err != KURO_OK) return err;
    gpio_set_level(PIN_TP_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_TP_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_TP_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
    uint8_t chip_id = 0U;
    if ((err = i2c_read_reg(s_dev_touch, 0xA8, &chip_id, 1U)) != KURO_OK) {
        return err;
    }
    s_touch_awake = true;
    return KURO_OK;
}

bool kuro_hal_touch_poll(uint16_t *x, uint16_t *y) {
    if (!s_touch_awake || !x || !y || s_dev_touch == NULL) {
        return false;
    }
    uint8_t td_status = 0U;
    if (i2c_read_reg(s_dev_touch, 0x02, &td_status, 1U) != KURO_OK) {
        return false;
    }
    if ((td_status & 0x0FU) == 0U) {
        return false;
    }
    uint8_t buf[4] = {0};
    if (i2c_read_reg(s_dev_touch, 0x03, buf, sizeof(buf)) != KURO_OK) {
        return false;
    }
    uint16_t px = (uint16_t)((((uint16_t)buf[0] & 0x0FU) << 8) | buf[1]);
    uint16_t py = (uint16_t)((((uint16_t)buf[2] & 0x0FU) << 8) | buf[3]);
    if (px >= KURO_EPD_WIDTH) px = KURO_EPD_WIDTH - 1U;
    if (py >= KURO_EPD_HEIGHT) py = KURO_EPD_HEIGHT - 1U;
    *x = px;
    *y = py;
    return true;
}
#endif
