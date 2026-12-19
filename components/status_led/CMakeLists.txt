include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/e4m.cmake)
e4m_component(PRIV_REQUIRES app_events product esp_driver_ledc esp_timer
              led_strip log)
