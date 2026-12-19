#include "sdkconfig.h"
#if CONFIG_E4M_STATUS_LED_WS2812

#include "e4m/product.hpp"
#include "led_strip.h"
#include "led_strip_rmt.h"
#include "pixel.hpp"

namespace e4m::status_led {
namespace {

constexpr uint32_t kRmtResolutionHz = 10 * 1000 * 1000;

led_strip_handle_t g_strip = nullptr;

}  // namespace

esp_err_t pixel_open() {
  led_strip_config_t strip = {};
  strip.strip_gpio_num = product::kLedPin;
  strip.max_leds = 1;
  strip.led_model = LED_MODEL_WS2812;
  strip.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;

  led_strip_rmt_config_t rmt = {};
  rmt.clk_src = RMT_CLK_SRC_DEFAULT;
  rmt.resolution_hz = kRmtResolutionHz;
  return led_strip_new_rmt_device(&strip, &rmt, &g_strip);
}

esp_err_t pixel_show(Frame frame) {
  if (frame == Frame{}) return led_strip_clear(g_strip);
  const esp_err_t err =
      led_strip_set_pixel(g_strip, 0, frame.r, frame.g, frame.b);
  return err == ESP_OK ? led_strip_refresh(g_strip) : err;
}

}  // namespace e4m::status_led

#endif  // CONFIG_E4M_STATUS_LED_WS2812
