#include "ui_kit.h"

#include <time.h>

#include "router.h"
#include "tdeck.h"

namespace Kit {
const lv_color_t kPanel = LV_COLOR_MAKE(0x1E, 0x1E, 0x1E);
const lv_color_t kTeal = LV_COLOR_MAKE(0x26, 0xA6, 0x9A);
const lv_color_t kAmber = LV_COLOR_MAKE(0xFF, 0xB3, 0x00);
const lv_color_t kGrey = LV_COLOR_MAKE(0x9E, 0x9E, 0x9E);
const lv_color_t kRed = LV_COLOR_MAKE(0xEF, 0x53, 0x50);
const lv_color_t kWhite = LV_COLOR_MAKE(0xFF, 0xFF, 0xFF);

namespace {
const lv_color_t kBg = LV_COLOR_MAKE(0x12, 0x12, 0x12);
const lv_color_t kHeader = LV_COLOR_MAKE(0x00, 0x69, 0x5C);
lv_obj_t *status;
lv_timer_t *timer;

void updateStatus(lv_timer_t *) {
    if (!status) return;
    char clock[8] = "";
    const time_t now = time(nullptr);
    if (now > 1700000000) {
        tm t;
        localtime_r(&now, &t);
        strftime(clock, sizeof(clock), "%H:%M", &t);
    }
    router_status_t r;
    router_get_status(&r);
    char buf[48];
    snprintf(buf, sizeof(buf), "%s  %s  %d%%", r.uplink == UPLINK_UP ? LV_SYMBOL_WIFI : LV_SYMBOL_CLOSE, clock,
             Power::batteryPercent());
    setText(status, buf);
}

void plain(lv_obj_t *o) {
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
}

lv_obj_t *row(lv_obj_t *parent) {
    lv_obj_t *r = lv_obj_create(parent);
    plain(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}

void runAction(lv_event_t *e) { reinterpret_cast<Action>(lv_event_get_user_data(e))(); }
void *ptr(Action a) { return reinterpret_cast<void *>(a); }
}  // namespace

lv_obj_t *screen(const char *title, Action back, lv_obj_t **footer) {
    static bool first = true;
    if (first) {
        first = false;
        lv_timer_create(updateStatus, 2000, nullptr);
    }
    if (timer) lv_timer_delete(timer);
    timer = nullptr;
    Input::resetGroup();

    lv_obj_t *scr = lv_obj_create(nullptr);
    plain(scr);
    lv_obj_set_style_bg_color(scr, kBg, 0);
    lv_obj_set_style_pad_row(scr, 0, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = row(scr);
    lv_obj_set_height(hdr, 28);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(hdr, kHeader, 0);
    lv_obj_set_style_pad_hor(hdr, 6, 0);
    if (back) {
        lv_obj_t *b = lv_button_create(hdr);
        lv_obj_set_size(b, 32, 24);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, runAction, LV_EVENT_CLICKED, ptr(back));
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, LV_SYMBOL_LEFT);
        lv_obj_center(l);
    }
    lv_obj_t *t = lv_label_create(hdr);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(t, kWhite, 0);
    lv_obj_set_flex_grow(t, 1);
    status = lv_label_create(hdr);
    lv_obj_set_style_text_font(status, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(status, kWhite, 0);
    lv_obj_add_event_cb(status, [](lv_event_t *e) {
        if (status == lv_event_get_target(e)) status = nullptr;
    }, LV_EVENT_DELETE, nullptr);
    updateStatus(nullptr);

    lv_obj_t *content = lv_obj_create(scr);
    plain(content);
    lv_obj_set_width(content, lv_pct(100));
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(content, 6, 0);
    lv_obj_set_style_pad_row(content, 4, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);

    if (footer) {
        lv_obj_t *f = row(scr);
        lv_obj_set_height(f, 36);
        lv_obj_set_style_bg_opa(f, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(f, kPanel, 0);
        lv_obj_set_style_pad_all(f, 3, 0);
        lv_obj_set_style_pad_column(f, 3, 0);
        *footer = f;
    }

    lv_obj_t *old = lv_screen_active();  // may own the button whose event we are in
    lv_screen_load(scr);
    if (old && old != scr) lv_obj_delete_async(old);
    lv_indev_reset(nullptr, nullptr);
    Input::blockUntilReleased();
    return content;
}

lv_timer_t *poll(void (*cb)(lv_timer_t *), uint32_t ms) {
    if (timer) lv_timer_delete(timer);
    timer = lv_timer_create(cb, ms, nullptr);
    return timer;
}

lv_obj_t *label(lv_obj_t *parent, const std::string &text, lv_color_t color, const lv_font_t *font) {
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_label_set_text(l, text.c_str());
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_font(l, font, 0);
    if (text.empty()) lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);  // no gap until there is something to say
    return l;
}

void setText(lv_obj_t *l, const std::string &text) {
    if (text == lv_label_get_text(l)) return;
    lv_label_set_text(l, text.c_str());
    if (text.empty()) lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *button(lv_obj_t *parent, const std::string &text, lv_event_cb_t cb, void *user, bool grow) {
    lv_obj_t *b = lv_button_create(parent);
    if (grow) lv_obj_set_flex_grow(b, 1);
    else lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(b, 6, 0);
    lv_obj_set_style_pad_hor(b, 4, 0);
    lv_obj_set_style_bg_color(b, kTeal, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text.c_str());
    lv_obj_center(l);
    return b;
}

lv_obj_t *listRow(lv_obj_t *parent, const std::string &left, const std::string &right, lv_event_cb_t cb, int index) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(b, kPanel, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 7, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(index)));
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_label_set_text(l, left.c_str());
    lv_obj_set_flex_grow(l, 1);
    lv_obj_t *r = lv_label_create(b);
    lv_label_set_text(r, right.c_str());
    lv_obj_set_style_text_color(r, kGrey, 0);
    return b;
}

lv_obj_t *field(lv_obj_t *parent, const char *name, const std::string &value, const char *hint, bool password,
                int maxLen) {
    lv_obj_t *r = row(parent);
    lv_obj_t *l = lv_label_create(r);
    lv_label_set_text(l, name);
    lv_obj_set_width(l, 92);
    lv_obj_set_style_text_color(l, kGrey, 0);
    lv_obj_t *ta = lv_textarea_create(r);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, maxLen);
    lv_textarea_set_password_mode(ta, password);
    lv_textarea_set_text(ta, value.c_str());
    if (hint) lv_textarea_set_placeholder_text(ta, hint);
    lv_obj_set_flex_grow(ta, 1);
    lv_obj_set_style_pad_all(ta, 5, 0);
    lv_obj_add_event_cb(ta, [](lv_event_t *) { lv_group_focus_next(Input::group()); }, LV_EVENT_READY, nullptr);
    return ta;
}

lv_obj_t *toggle(lv_obj_t *parent, const char *name, bool on) {
    lv_obj_t *r = row(parent);
    lv_obj_set_style_pad_right(r, 3, 0);
    lv_obj_set_style_pad_ver(r, 3, 0);
    lv_obj_t *l = lv_label_create(r);
    lv_label_set_text(l, name);
    lv_obj_set_flex_grow(l, 1);
    lv_obj_set_style_text_color(l, kGrey, 0);
    lv_obj_t *s = lv_switch_create(r);
    lv_obj_set_size(s, 44, 22);
    if (on) lv_obj_add_state(s, LV_STATE_CHECKED);
    return s;
}

std::string text(lv_obj_t *ta) { return lv_textarea_get_text(ta); }
bool isOn(lv_obj_t *s) { return lv_obj_has_state(s, LV_STATE_CHECKED); }
int indexOf(lv_event_t *e) { return static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))); }
void focus(lv_obj_t *o) { lv_group_focus_obj(o); }

void message(const char *title, const std::string &text, Action next) {
    lv_obj_t *c = screen(title, next);
    label(c, text);
    focus(button(c, "OK", runAction, ptr(next)));
}

void confirm(const char *title, const std::string &text, const char *yes, Action onYes, Action onNo) {
    lv_obj_t *c = screen(title, onNo);
    label(c, text);
    button(c, yes, runAction, ptr(onYes));
    focus(button(c, "Cancel", runAction, ptr(onNo)));
}
}  // namespace Kit
