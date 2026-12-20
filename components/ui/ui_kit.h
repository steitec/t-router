#pragma once
// Building blocks shared by the screens (look and behaviour as in t-SSH).
#include <lvgl.h>

#include <string>

#include "ui.h"

namespace Kit {
extern const lv_color_t kPanel, kTeal, kAmber, kGrey, kRed, kWhite;

using Action = void (*)();

// New screen with a header. back = nullptr: no back button. Returns the scrollable content (column).
lv_obj_t *screen(const char *title, Action back, lv_obj_t **footer = nullptr);
lv_timer_t *poll(void (*cb)(lv_timer_t *), uint32_t ms);  // ends with the screen

lv_obj_t *label(lv_obj_t *parent, const std::string &text, lv_color_t color = kWhite,
                const lv_font_t *font = &lv_font_montserrat_14);
void setText(lv_obj_t *label, const std::string &text);  // redraws only if it changed
lv_obj_t *button(lv_obj_t *parent, const std::string &text, lv_event_cb_t cb, void *user = nullptr, bool grow = false);
// Row for lists: main text left, grey text right
lv_obj_t *listRow(lv_obj_t *parent, const std::string &left, const std::string &right, lv_event_cb_t cb, int index);
lv_obj_t *field(lv_obj_t *parent, const char *name, const std::string &value, const char *hint = nullptr,
                bool password = false, int maxLen = 63);
lv_obj_t *toggle(lv_obj_t *parent, const char *name, bool on);
std::string text(lv_obj_t *textarea);
bool isOn(lv_obj_t *toggle);
int indexOf(lv_event_t *e);

void message(const char *title, const std::string &text, Action next);
void confirm(const char *title, const std::string &text, const char *yes, Action onYes, Action onNo);
void focus(lv_obj_t *obj);
}
