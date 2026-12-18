include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/e4m.cmake)
e4m_component(REQUIRES product app_events e4m_json auth settings mqtt_link ota
                       system units net
              PRIV_REQUIRES esp_http_server esp_netif esp_timer esp_system
                            esp_app_format app_update lwip heap freertos log)

# The web UI of the project as one blob (tools/build_web.py --pack-cpp).
if(NOT CMAKE_BUILD_EARLY_EXPANSION AND TARGET ${COMPONENT_LIB})
    e4m_embed_web(${COMPONENT_LIB})
endif()
