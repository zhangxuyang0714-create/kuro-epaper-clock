#ifndef KURO_APP_H
#define KURO_APP_H

#include "gfx_1bit.h"
#include "power_manager.h"

#define KURO_FW_VERSION_STR      "3.1.1"
#define KURO_PWR_LONG_PRESS_MS   2000U
#define KURO_PWR_POLL_STEP_MS    50U
#define KURO_TOUCH_WINDOW_MS     8000U
#define KURO_TOUCH_POLL_STEP_MS  50U

/* Executes one complete KURO wakeup -> render -> interact -> schedule -> sleep cycle.
 * Hardware-independent via board_hal.h so both ESP32-S3 firmware and Linux Mock-HAL E2E tests
 * execute the exact same application code.
 */
void kuro_app_run_cycle(kuro_rtc_state_t *rtc_state, kuro_fb_t *last_fb);

#endif /* KURO_APP_H */
