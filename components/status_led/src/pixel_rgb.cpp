#include "sdkconfig.h"
#if CONFIG_E4M_STATUS_LED_RGB

#include "driver/ledc.h"
#include "e4m/product.hpp"
#include "e4m/status_led/table.hpp"
#include "pixel.hpp"

// Common anode: a low pin lights its colour. LEDC timer 1 and channels 1 to 3
// belong to this file; timer 0 and channel 0 stay free for a buzzer.
namespace e4m::status_led {
namespace {

constexpr uint32_t kPwmHz = 1000;
static_assert(product::kLedRgbPins.size() == 3);

ledc_channel_t channel(size_t i) {
  return static_cast<ledc_channel_t>(LEDC_CHANNEL_1 + i);
}

}  // namespace

esp_err_t pixel_open() {
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.duty_resolution = LEDC_TIMER_8_BIT;
  t.timer_num = LEDC_TIMER_1;
  t.freq_hz = kPwmHz;
  t.clk_cfg = LEDC_AUTO_CLK;
  esp_err_t err = ledc_timer_config(&t);
  for (size_t i = 0; i < product::kLedRgbPins.size() && err == ESP_OK; ++i) {
    ledc_channel_config_t c = {};
    c.gpio_num = product::kLedRgbPins[i];
    c.speed_mode = LEDC_LOW_SPEED_MODE;
    c.channel = channel(i);
    c.timer_sel = LEDC_TIMER_1;
    c.flags.output_invert = 1;
    err = ledc_channel_config(&c);
  }
  return err;
}

esp_err_t pixel_show(Frame frame) {
  const uint8_t levels[] = {frame.r, frame.g, frame.b};
  esp_err_t err = ESP_OK;
  for (size_t i = 0; i < 3 && err == ESP_OK; ++i) {
    err = ledc_set_duty(LEDC_LOW_SPEED_MODE, channel(i),
                        table::plain_led_duty(levels[i]));
    if (err == ESP_OK) err = ledc_update_duty(LEDC_LOW_SPEED_MODE, channel(i));
  }
  return err;
}

}  // namespace e4m::status_led

#endif  // CONFIG_E4M_STATUS_LED_RGB
