set(US_CONFIG_DIR ${CMAKE_SOURCE_DIR}/programs/us_config)

us3_add_gui_test(test_us_advanced_gui
    SOURCES
        test_us_advanced_gui.cpp
        ${US_CONFIG_DIR}/us_advanced.cpp
        ${US_CONFIG_DIR}/us_advanced.h
    LIBRARIES
        UltraScan3::Gui_Static
    INCLUDE_DIRECTORIES
        ${US_CONFIG_DIR}
    LABELS
        programs;config
)

us3_add_gui_test(test_us_calibration_history
    SOURCES
        test_us_calibration_history.cpp
        ${US_CONFIG_DIR}/us_calibration_history.cpp
        ${US_CONFIG_DIR}/us_newxpnhost_db.cpp
        ${US_CONFIG_DIR}/us_newxpnhost_db.h
    LIBRARIES
        UltraScan3::Gui_Static
    INCLUDE_DIRECTORIES
        ${US_CONFIG_DIR}
    LABELS
        programs;config;screenshot
)
# The entry form shows the local time, so its picture needs one time zone. The rule works without a zone database.
set_property(TEST test_us_calibration_history APPEND PROPERTY ENVIRONMENT "TZ=EST5EDT,M3.2.0,M11.1.0")
