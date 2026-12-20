// Copied from T-Boot (https://github.com/steitec/t-boot), MIT license.
#pragma once
// TBootApi - include this in a firmware that should cooperate with T-Boot.
//
//  * tbootReturnToLauncher(): jump back to the T-Boot launcher (e.g. on a hotkey)
//  * tbootActiveSlot():       slot index this firmware was started from (-1 = unknown)
//  * tbootDataDir():          private folder on the shared "storage" LittleFS ("/slotN")
//  * tbootNvsNamespace():     private NVS namespace ("nvs_slotN")
//  * tbootKbLightLevel():     keyboard light level from T-Boot's settings (0 off .. 3 high)
//  * tbootSleepMinutes():     sleep time from T-Boot's settings (0 = off, 1, 5, 10)
//
// TBootKeyboard.h holds the level/duty/sleep helpers, TBootKbLight.h the keyboard commands
// (T-Keyboard firmware only, include it where Arduino Wire is available).
//
// The shared LittleFS partition has the label "storage". Mount it e.g. with
//    LittleFS.begin(false, "/fs", 10, "storage");
// and keep all files below tbootDataDir() (or "/shared" for shared data).

#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <nvs.h>
#include <stdio.h>

#include "TBootKeyboard.h"

static inline void tbootReturnToLauncher() {
    const esp_partition_t* factory =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    if (!factory) return;
    // Selecting the factory partition erases otadata -> bootloader starts T-Boot.
    if (esp_ota_set_boot_partition(factory) == ESP_OK) esp_restart();
}

static inline int tbootActiveSlot() {
    nvs_handle_t h;
    int8_t slot = -1;
    if (nvs_open("tboot", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i8(h, "active", &slot);
        nvs_close(h);
    }
    if (slot >= 0) return slot;
    // Fallback: derive the slot from the running partition.
    const esp_partition_t* run = esp_ota_get_running_partition();
    if (run && run->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_0 && run->subtype <= ESP_PARTITION_SUBTYPE_APP_OTA_15)
        return run->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0;
    return -1;
}

static inline const char* tbootDataDir() {
    static char buf[12];
    int s = tbootActiveSlot();
    snprintf(buf, sizeof(buf), s >= 0 ? "/slot%d" : "/shared", s);
    return buf;
}

static inline const char* tbootNvsNamespace() {
    static char buf[16];
    int s = tbootActiveSlot();
    snprintf(buf, sizeof(buf), "nvs_slot%d", s < 0 ? 9 : s);
    return buf;
}

static inline uint8_t tbootReadSetting(const char* key, uint8_t fallback) {
    nvs_handle_t h;
    uint8_t v = fallback;
    if (nvs_open("tboot", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, key, &v);
        nvs_close(h);
    }
    return v;
}

// Keyboard light level chosen in T-Boot's settings; the default without T-Boot or setting.
static inline uint8_t tbootKbLightLevel() {
    return tbootSanitizeKbLevel(tbootReadSetting("kblight", TBOOT_KB_LEVEL_DEFAULT));
}

// Sleep time in minutes chosen in T-Boot's settings (0 = off); the default without T-Boot or setting.
static inline uint8_t tbootSleepMinutes() {
    return tbootSanitizeSleepMinutes(tbootReadSetting("sleep", TBOOT_SLEEP_DEFAULT_MIN));
}
