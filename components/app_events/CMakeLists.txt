include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/e4m.cmake)
e4m_component(REQUIRES product
              PRIV_REQUIRES esp_event esp_timer log)
