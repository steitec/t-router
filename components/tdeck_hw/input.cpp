#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>

#include "TBootKeyboard.h"
#include "pins.h"
#include "tdeck.h"

namespace {
constexpr int kStep = 2;  // trackball pulses per focus step
i2c_master_bus_handle_t bus;
i2c_master_dev_handle_t kb, touch;
lv_indev_t *touchIndev, *keyIndev;
lv_group_t *grp;

uint32_t nowMs() { return esp_timer_get_time() / 1000; }
uint32_t lastActivity;

std::atomic<int> tbPrev{0}, tbNext{0};
void IRAM_ATTR isrPrev(void *) { tbPrev++; }
void IRAM_ATTR isrNext(void *) { tbNext++; }

char injected[160];
size_t injHead, injTail;
uint32_t clickUntil;
bool clicking;  // injected click

bool blockClick, blockTouch;  // ignore until released
bool asleep, woken;
bool settling;  // after the waking click: drop the rest of the roll
uint32_t lastPulse;

bool clickPin() {
    if (clicking && static_cast<int32_t>(clickUntil - nowMs()) <= 0) clicking = false;
    return clicking || gpio_get_level(static_cast<gpio_num_t>(PIN_TB_PRESS)) == 0;
}

bool clickHeld() {
    const bool p = clickPin();
    if (p && asleep) {
        asleep = false;
        woken = blockClick = settling = true;
        lastPulse = lastActivity = nowMs();
    }
    if (blockClick) {
        if (!p) blockClick = false;
        return false;
    }
    if (p) lastActivity = nowMs();
    return p;
}

int takeRoll() {  // -1 previous, 1 next, 0 nothing
    const int p = tbPrev, n = tbNext;
    if (asleep || settling) {
        tbPrev = tbNext = 0;
        if (p || n || blockClick) lastPulse = nowMs();
        else if (!asleep && tbootTrackballSettled(nowMs(), lastPulse)) settling = false;
        return 0;
    }
    if (p < kStep && n < kStep) return 0;
    tbPrev = tbNext = 0;
    lastActivity = nowMs();
    return p > n ? -1 : 1;
}

char readKey() {
    if (injHead != injTail) {
        const char c = injected[injTail];
        injTail = (injTail + 1) % sizeof(injected);
        lastActivity = nowMs();
        return c;
    }
    static uint32_t last;
    if (nowMs() - last < 15) return 0;
    last = nowMs();
    uint8_t c = 0;
    if (i2c_master_receive(kb, &c, 1, 20) != ESP_OK || !c) return 0;
    if (asleep) return 0;
    lastActivity = nowMs();
    return static_cast<char>(c);
}

void keypadRead(lv_indev_t *, lv_indev_data_t *data) {
    static bool pressed;
    static uint32_t key;
    data->state = LV_INDEV_STATE_RELEASED;
    data->key = key;
    if (clickHeld()) {
        data->key = key = LV_KEY_ENTER;
        data->state = LV_INDEV_STATE_PRESSED;
        pressed = true;
        return;
    }
    if (pressed) {  // every key needs its release
        pressed = false;
        data->continue_reading = injHead != injTail;
        return;
    }
    const int roll = takeRoll();
    const char c = roll ? 0 : readKey();
    if (roll) key = roll < 0 ? LV_KEY_PREV : LV_KEY_NEXT;
    else if (c == '\r' || c == '\n') key = LV_KEY_ENTER;
    else if (c == '\b') key = LV_KEY_BACKSPACE;
    else if (static_cast<uint8_t>(c) >= 0x20 && static_cast<uint8_t>(c) < 0x7F) key = static_cast<uint8_t>(c);
    else return;
    data->key = key;
    data->state = LV_INDEV_STATE_PRESSED;
    pressed = true;
    data->continue_reading = true;
}

bool touchRegs(uint16_t reg, uint8_t *buf, size_t n) {
    const uint8_t r[2] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
    return i2c_master_transmit_receive(touch, r, 2, buf, n, 20) == ESP_OK;
}

bool readTouch(lv_point_t &pt) {
    static bool down;
    static lv_point_t last;
    static uint32_t polled;
    if (touch && nowMs() - polled >= 10) {
        polled = nowMs();
        uint8_t status = 0;
        if (!touchRegs(0x814E, &status, 1)) down = false;
        else if (status & 0x80) {
            uint8_t p[4];
            down = (status & 0x0F) && touchRegs(0x8150, p, 4);
            if (down) {  // the GT911 reports portrait coordinates
                last.x = std::clamp<int>(p[2] | p[3] << 8, 0, SCREEN_W - 1);
                last.y = std::clamp<int>(SCREEN_H - 1 - (p[0] | p[1] << 8), 0, SCREEN_H - 1);
            }
            const uint8_t ack[3] = {0x81, 0x4E, 0};
            i2c_master_transmit(touch, ack, 3, 20);
        }
    }
    pt = last;
    return down;
}

void touchRead(lv_indev_t *, lv_indev_data_t *data) {
    const bool down = readTouch(data->point);
    if (asleep && down) blockTouch = true;  // touch does not wake
    if (blockTouch && !down) blockTouch = false;
    const bool use = down && !blockTouch;
    if (use) lastActivity = nowMs();
    data->state = use ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

i2c_master_dev_handle_t addDevice(uint16_t addr) {
    i2c_device_config_t c = {};
    c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    c.device_address = addr;
    c.scl_speed_hz = 400000;
    i2c_master_dev_handle_t h = nullptr;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &c, &h));
    return h;
}
}  // namespace

namespace Input {
void begin() {
    i2c_master_bus_config_t c = {};
    c.i2c_port = I2C_NUM_0;
    c.sda_io_num = static_cast<gpio_num_t>(PIN_I2C_SDA);
    c.scl_io_num = static_cast<gpio_num_t>(PIN_I2C_SCL);
    c.clk_source = I2C_CLK_SRC_DEFAULT;
    c.glitch_ignore_cnt = 7;
    c.flags.enable_internal_pullup = true;
    ESP_ERROR_CHECK(i2c_new_master_bus(&c, &bus));
    esp_log_level_set("i2c.master", ESP_LOG_NONE);  // the keyboard does not answer right after power-on
    kb = addDevice(KB_I2C_ADDR);
    for (const uint16_t a : {TOUCH_I2C_ADDR, TOUCH_I2C_ADDR_2})
        if (!touch && i2c_master_probe(bus, a, 50) == ESP_OK) touch = addDevice(a);

    gpio_config_t g = {};
    g.mode = GPIO_MODE_INPUT;
    g.pull_up_en = GPIO_PULLUP_ENABLE;
    g.pin_bit_mask = 1ULL << PIN_TB_PRESS;
    gpio_config(&g);
    g.pin_bit_mask = 1ULL << PIN_TB_UP | 1ULL << PIN_TB_DOWN | 1ULL << PIN_TB_LEFT | 1ULL << PIN_TB_RIGHT;
    g.intr_type = GPIO_INTR_NEGEDGE;
    gpio_config(&g);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(static_cast<gpio_num_t>(PIN_TB_UP), isrPrev, nullptr);
    gpio_isr_handler_add(static_cast<gpio_num_t>(PIN_TB_LEFT), isrPrev, nullptr);
    gpio_isr_handler_add(static_cast<gpio_num_t>(PIN_TB_DOWN), isrNext, nullptr);
    gpio_isr_handler_add(static_cast<gpio_num_t>(PIN_TB_RIGHT), isrNext, nullptr);
    lastActivity = nowMs();

    grp = lv_group_create();
    lv_group_set_default(grp);
    touchIndev = lv_indev_create();
    lv_indev_set_type(touchIndev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touchIndev, touchRead);
    keyIndev = lv_indev_create();
    lv_indev_set_type(keyIndev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(keyIndev, keypadRead);
    lv_indev_set_group(keyIndev, grp);
}

lv_group_t *group() { return grp; }

void resetGroup() {
    lv_group_remove_all_objs(grp);
    lv_group_set_editing(grp, false);
}

void blockUntilReleased() {
    lv_indev_wait_release(keyIndev);
    lv_indev_wait_release(touchIndev);
    blockClick = clickPin();
    blockTouch = true;
}

uint32_t lastActivityMs() { return lastActivity; }

void setAsleep(bool on) {
    asleep = on;
    woken = false;
}

bool takeWake() {
    const bool w = woken;
    woken = false;
    return w;
}

bool keyboardDetect() {
    const uint8_t query = 0x08;
    const uint32_t start = nowMs();
    while (i2c_master_transmit(kb, &query, 1, 20) != ESP_OK) {
        if (nowMs() - start > 1000) return false;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    uint8_t r[2] = {};
    return i2c_master_receive(kb, r, 2, 50) == ESP_OK && tbootIsTKeyboardReply(r[0], r[1]);
}

void keyboardCommand(uint8_t cmd, int arg) {
    const uint8_t b[2] = {cmd, static_cast<uint8_t>(arg)};
    i2c_master_transmit(kb, b, arg >= 0 ? 2 : 1, 50);
}

void injectKeys(const char *s) {
    for (; *s; ++s) {
        const size_t next = (injHead + 1) % sizeof(injected);
        if (next == injTail) break;
        injected[injHead] = *s;
        injHead = next;
    }
}
void injectTrackball(int steps) {
    if (steps < 0) tbPrev += kStep;
    else tbNext += kStep;
}
void injectClick(uint32_t ms) {
    clicking = true;
    clickUntil = nowMs() + ms;
}
}  // namespace Input
