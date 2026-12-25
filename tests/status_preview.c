#include "kuro_ui.h"
#include "kuro_app.h"
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    kuro_ui_model_t m={.bat_valid=true,.bat_pct=85,.bat_mv=4000,.led_alert_enabled=true,
        .led_warn_pct=20,.led_crit_pct=10,.fw_version=KURO_FW_VERSION_STR,
        .last_sync_label="01/01 12:00",.ap_ssid="KURO-DEMO",.ap_pass="EXAMPLE!"};
    if (argc>1) m.ap_active=true;
    (void)argv;
    kuro_fb_t fb;
    kuro_ui_render_page(&fb,KURO_PAGE_BATTERY_MAINT,&m);
    printf("P4\n200 200\n");
    for(int i=0;i<5000;i++) putchar(fb.buf[i]^255);
}
