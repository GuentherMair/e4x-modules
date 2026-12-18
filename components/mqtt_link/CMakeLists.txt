include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/e4m.cmake)
e4m_component(REQUIRES product app_events e4m_json settings net
              PRIV_REQUIRES mqtt mbedtls nvs_flash esp_netif esp_wifi
                            esp_timer esp_system esp_app_format app_update
                            esp_hw_support heap freertos log)
