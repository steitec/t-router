// Copied from T-Boot (https://github.com/steitec/t-boot), MIT license.
#pragma once
// TBootKeyboard - keyboard light levels and sleep timing shared by T-Boot and its slots.
// Pure logic without ESP-IDF or Arduino, so it can be tested on the host.
//
// The features need the T-Keyboard firmware on the keyboard controller
// (https://github.com/steitec/t-keyboard); with LilyGO's original firmware
// nothing is switched.

#include <stdint.h>

constexpr uint8_t TBOOT_KB_ADDR = 0x55;

constexpr uint8_t TBOOT_KB_LEVEL_OFF = 0;
constexpr uint8_t TBOOT_KB_LEVEL_LOW = 1;
constexpr uint8_t TBOOT_KB_LEVEL_MEDIUM = 2;
constexpr uint8_t TBOOT_KB_LEVEL_HIGH = 3;
constexpr uint8_t TBOOT_KB_LEVEL_DEFAULT = TBOOT_KB_LEVEL_MEDIUM;

constexpr uint8_t TBOOT_SLEEP_DEFAULT_MIN = 5;

// Stored keyboard light level (NVS tboot/kblight): 0..3, anything else -> default.
static inline uint8_t tbootSanitizeKbLevel(int raw) {
    return (raw >= TBOOT_KB_LEVEL_OFF && raw <= TBOOT_KB_LEVEL_HIGH) ? static_cast<uint8_t>(raw) : TBOOT_KB_LEVEL_DEFAULT;
}

// Stored sleep time in minutes (NVS tboot/sleep): 0 (off), 1, 5, 10, anything else -> default.
static inline uint8_t tbootSanitizeSleepMinutes(int raw) {
    return (raw == 0 || raw == 1 || raw == 5 || raw == 10) ? static_cast<uint8_t>(raw) : TBOOT_SLEEP_DEFAULT_MIN;
}

// PWM duty of the keyboard light for a level. Medium is the original firmware's ALT+B default.
static inline uint8_t tbootKbLightDuty(uint8_t level) {
    switch (level) {
        case TBOOT_KB_LEVEL_OFF: return 0;
        case TBOOT_KB_LEVEL_LOW: return 50;
        case TBOOT_KB_LEVEL_HIGH: return 255;
        default: return 127;
    }
}

// True when nothing happened for `minutes` (0 = never). millis() may wrap, and a time stored by
// another task just after nowMs was read ("in the future") counts as age 0.
static inline bool tbootSleepDue(uint32_t nowMs, uint32_t lastActivityMs, uint8_t minutes) {
    if (minutes == 0) return false;
    uint32_t age = nowMs - lastActivityMs;
    if (age >= 0x80000000u) age = 0;
    return age >= minutes * 60000u;
}

// Next sleep time in a menu: off -> 1 -> 5 -> 10 -> off (dir > 0), backwards for dir < 0.
static inline uint8_t tbootNextSleepMinutes(uint8_t m, int dir) {
    static const uint8_t steps[] = {0, 1, 5, 10};
    const uint8_t cur = tbootSanitizeSleepMinutes(m);
    int i = 0;
    while (steps[i] != cur) ++i;
    i = (i + (dir < 0 ? 3 : 1)) % 4;
    return steps[i];
}

// Answer of the keyboard controller to the version query 0x08: T-Keyboard sends 0xC3 <version>.
static inline bool tbootIsTKeyboardReply(uint8_t b0, uint8_t b1) { return b0 == 0xC3 && b1 >= 1; }

// After the trackball woke the T-Deck, the rest of the roll must not move anything: pulses are
// dropped until the trackball has been quiet for `quietMs` since the last pulse (millis() may wrap).
static inline bool tbootTrackballSettled(uint32_t nowMs, uint32_t lastPulseMs, uint32_t quietMs = 250) {
    return nowMs - lastPulseMs >= quietMs;
}
