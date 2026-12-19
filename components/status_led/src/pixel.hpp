#pragma once

#include "e4m/status_led/frame.hpp"
#include "esp_err.h"

namespace e4m::status_led {

// The LED on the board. CONFIG_E4M_STATUS_LED_* picks the file behind it.
esp_err_t pixel_open();
esp_err_t pixel_show(Frame frame);

}  // namespace e4m::status_led
