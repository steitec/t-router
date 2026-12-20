#include <driver/gpio.h>
#include <driver/usb_serial_jtag.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "TBootApi.h"
#include "pins.h"
#include "BatteryGauge.h"
#include "tdeck.h"

namespace Power {
constexpr float kBatDivider = 2.0f;  // as in T-Boot
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali;

static void output(int pin, int level) {
    gpio_reset_pin(static_cast<gpio_num_t>(pin));
    gpio_set_level(static_cast<gpio_num_t>(pin), level);
    gpio_set_direction(static_cast<gpio_num_t>(pin), GPIO_MODE_OUTPUT);
}

void begin() {
    output(PIN_POWER_ON, 1);
    output(PIN_SD_CS, 1);  // SD card and LoRa stay off the display's bus
    output(PIN_RADIO_CS, 1);
    adc_oneshot_unit_init_cfg_t unit = {};
    unit.unit_id = ADC_UNIT_1;
    if (adc_oneshot_new_unit(&unit, &adc) != ESP_OK) return;
    const adc_oneshot_chan_cfg_t ch = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    adc_oneshot_config_channel(adc, ADC_CHANNEL_3, &ch);
    adc_cali_curve_fitting_config_t c = {};
    c.unit_id = ADC_UNIT_1;
    c.atten = ADC_ATTEN_DB_12;
    c.bitwidth = ADC_BITWIDTH_DEFAULT;
    adc_cali_create_scheme_curve_fitting(&c, &cali);
}

static battery::Gauge gauge;

static void sample() {  // the gauge expects one sample every 2 s
    static int64_t last = -2000000;
    const int64_t now = esp_timer_get_time();
    if (!adc || !cali || now - last < 1900000) return;
    last = now;
    int sum = 0;
    for (int i = 0; i < 16; ++i) {
        int mv = 0;
        adc_oneshot_get_calibrated_result(adc, cali, ADC_CHANNEL_3, &mv);
        sum += mv;
    }
    gauge.addSample(static_cast<int>(sum / 16 * kBatDivider), usb_serial_jtag_is_connected());
}

int batteryPercent() {
    sample();
    return gauge.percent() < 0 ? 0 : gauge.percent();
}

bool charging() {
    sample();
    return gauge.charging();
}
}  // namespace Power

namespace PowerSave {
static bool tKeyboard, sleeping;
static uint8_t duty, minutes;

static void light() {
    if (duty > 30) Input::keyboardCommand(0x02, duty);
    Input::keyboardCommand(0x01, duty);
}

void begin() {
    minutes = tbootSleepMinutes();
    tKeyboard = Input::keyboardDetect();
    ESP_LOGI("power", "keyboard: %s, sleep: %d min", tKeyboard ? "T-Keyboard firmware" : "original firmware", minutes);
    if (!tKeyboard) return;
    duty = tbootKbLightDuty(tbootKbLightLevel());
    Input::keyboardCommand(0x04);  // characters; another slot may have left event mode on
    Input::keyboardCommand(0x06);
    light();
}

// Only display and keyboard light go off, the router keeps running.
void loop() {
    if (sleeping) {
        if (!Input::takeWake()) return;
        sleeping = false;
        Input::setAsleep(false);
        Display::setBacklight(true);
        if (tKeyboard) {
            Input::keyboardCommand(0x06);
            light();
        }
        return;
    }
    if (!tbootSleepDue(esp_timer_get_time() / 1000, Input::lastActivityMs(), minutes)) return;
    sleeping = true;
    Input::setAsleep(true);
    if (tKeyboard) Input::keyboardCommand(0x05);
    Display::setBacklight(false);
}

bool asleep() { return sleeping; }
}  // namespace PowerSave
