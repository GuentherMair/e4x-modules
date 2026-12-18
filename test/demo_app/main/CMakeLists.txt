idf_component_register(SRCS main.cpp
    PRIV_REQUIRES api app_events auth logbus mqtt_link net ota product
                  settings status_led system ui_button units)
