#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_st7789.h>
#include <esp_timer.h>

#include "pins.h"
#include "tdeck.h"

namespace {
constexpr int kLines = 24;
esp_lcd_panel_handle_t panel;
lv_display_t *disp;

bool onSent(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *) {
    lv_display_flush_ready(disp);
    return false;
}

void flush(lv_display_t *, const lv_area_t *a, uint8_t *px) {
    lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));
    esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
}

// voltages and gamma for this panel (same values as T-Boot and t-SSH use)
struct Cmd { uint8_t cmd, len, data[14]; };
const Cmd kTune[] = {
    {0xB2, 5, {0x0c, 0x0c, 0x00, 0x33, 0x33}},
    {0xB7, 1, {0x35}},
    {0xBB, 1, {0x28}},
    {0xC0, 1, {0x0C}},
    {0xC2, 2, {0x01, 0xFF}},
    {0xC3, 1, {0x10}},
    {0xC4, 1, {0x20}},
    {0xC6, 1, {0x0f}},
    {0xD0, 2, {0xa4, 0xa1}},
    {0xE0, 14, {0xd0, 0x00, 0x02, 0x07, 0x0a, 0x28, 0x32, 0x44, 0x42, 0x06, 0x0e, 0x12, 0x14, 0x17}},
    {0xE1, 14, {0xd0, 0x00, 0x02, 0x07, 0x0a, 0x28, 0x31, 0x54, 0x47, 0x0e, 0x1c, 0x17, 0x1b, 0x1e}},
};
}  // namespace

// LVGL's memory lives in PSRAM; the internal RAM belongs to WiFi and lwIP.
extern "C" {
void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
void *lv_malloc_core(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void *lv_realloc_core(void *p, size_t n) { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void lv_free_core(void *p) { heap_caps_free(p); }
void lv_mem_monitor_core(lv_mem_monitor_t *) {}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
}

namespace Display {
void begin() {
    setBacklight(false);
    spi_bus_config_t bus = {};
    bus.sclk_io_num = PIN_SPI_SCK;
    bus.mosi_io_num = PIN_SPI_MOSI;
    bus.miso_io_num = PIN_SPI_MISO;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = SCREEN_W * kLines * 2;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return esp_timer_get_time() / 1000; });
    disp = lv_display_create(SCREEN_W, SCREEN_H);

    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t ioCfg = {};
    ioCfg.cs_gpio_num = static_cast<gpio_num_t>(PIN_TFT_CS);
    ioCfg.dc_gpio_num = static_cast<gpio_num_t>(PIN_TFT_DC);
    ioCfg.pclk_hz = 40000000;
    ioCfg.trans_queue_depth = 4;
    ioCfg.lcd_cmd_bits = ioCfg.lcd_param_bits = 8;
    ioCfg.on_color_trans_done = onSent;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &ioCfg, &io));
    esp_lcd_panel_dev_config_t dev = {};
    dev.reset_gpio_num = GPIO_NUM_NC;
    dev.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;  // seen on the device: with RGB, red and blue are swapped
    dev.bits_per_pixel = 16;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &dev, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    for (const Cmd &c : kTune) esp_lcd_panel_io_tx_param(io, c.cmd, c.data, c.len);
    esp_lcd_panel_invert_color(panel, true);
    esp_lcd_panel_swap_xy(panel, true);  // landscape, keyboard below
    esp_lcd_panel_mirror(panel, true, false);

    const size_t bytes = SCREEN_W * kLines * 2;
    void *b1 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    void *b2 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(b1 && b2);
    lv_display_set_flush_cb(disp, flush);
    lv_display_set_buffers(disp, b1, b2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lv_refr_now(disp);  // no random pixels from before
    esp_lcd_panel_disp_on_off(panel, true);
    setBacklight(true);
}

void setBacklight(bool on) {
    gpio_set_direction(static_cast<gpio_num_t>(PIN_TFT_BL), GPIO_MODE_OUTPUT);
    gpio_set_level(static_cast<gpio_num_t>(PIN_TFT_BL), on);
}
}  // namespace Display
