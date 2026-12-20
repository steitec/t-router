// T-Deck hardware: display, keyboard, trackball, touch, battery. Everything except Power::begin()
// belongs to the UI task.
#pragma once

#include <lvgl.h>
#include <stdint.h>

#include <string>
#include <vector>

constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;

namespace Power {
void begin();          // first of all: switches on keyboard and display supply
int batteryPercent();
bool charging();  // on USB or a charger; the voltage then says nothing about the battery
}

namespace Display {
void begin();  // panel and LVGL
void setBacklight(bool on);
}

namespace Input {
void begin();  // I2C, trackball, LVGL input devices
lv_group_t *group();
void resetGroup();
void blockUntilReleased();  // the click that changed the screen must not reach the new one
uint32_t lastActivityMs();

// sleep: only a trackball click wakes
void setAsleep(bool on);
bool takeWake();

// keyboard controller, T-Keyboard firmware only
bool keyboardDetect();
void keyboardCommand(uint8_t cmd, int arg = -1);

// remote control (debug_console)
void injectKeys(const char *s);
void injectTrackball(int steps);  // < 0 = up
void injectClick(uint32_t ms);
}

// Read only. false = no card or not readable (FAT32)
namespace SdCard {
bool find(const char *extension, std::vector<std::string> &files);  // in / and /wireguard
bool read(const std::string &file, std::string &content, size_t max);  // false also if it is larger
}

namespace PowerSave {
void begin();
void loop();
bool asleep();
}
