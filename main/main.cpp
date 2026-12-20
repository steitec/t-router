// t-router: WiFi NAT router for the LilyGO T-Deck, runs as a T-Boot slot
#include <esp_log.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lvgl.h>

#include "crash_log.h"
#include "debug_console.h"
#include "router.h"
#include "settings.h"
#include "tdeck.h"
#include "ui.h"
#include "vpn.h"

// Display, input and serial console share one task: LVGL is not thread-safe.
static void uiTask(void *) {
    Display::begin();
    Input::begin();
    PowerSave::begin();
    Ui::begin();
    DebugConsole::begin();
    esp_task_wdt_add(nullptr);
    for (;;) {
        esp_task_wdt_reset();
        DebugConsole::poll();
        PowerSave::loop();
        const uint32_t wait = lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(wait < 5 ? 5 : wait > 20 ? 20 : wait));
    }
}

extern "C" void app_main() {
    Power::begin();
    settings_init();
    crash_log_init();
    router_start();
    vpn_start();
    xTaskCreatePinnedToCore(uiTask, "ui", 12288, nullptr, 4, nullptr, 1);
}
