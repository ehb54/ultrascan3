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

us3_add_gui_test(test_us_config_windows
    SOURCES
        test_us_config_windows.cpp
        ${US_CONFIG_DIR}/us_admin.cpp
        ${US_CONFIG_DIR}/us_admin.h
        ${US_CONFIG_DIR}/us_advanced.cpp
        ${US_CONFIG_DIR}/us_advanced.h
        ${US_CONFIG_DIR}/us_color.cpp
        ${US_CONFIG_DIR}/us_color.h
        ${US_CONFIG_DIR}/us_config.cpp
        ${US_CONFIG_DIR}/us_config.h
        ${US_CONFIG_DIR}/us_database.cpp
        ${US_CONFIG_DIR}/us_database.h
        ${US_CONFIG_DIR}/us_font.cpp
        ${US_CONFIG_DIR}/us_font.h
        ${US_CONFIG_DIR}/us_newxpnhost_db.cpp
        ${US_CONFIG_DIR}/us_newxpnhost_db.h
        ${US_CONFIG_DIR}/us_xpnhost.cpp
        ${US_CONFIG_DIR}/us_xpnhost.h
        ${US_CONFIG_DIR}/us_xpnhost_db.cpp
        ${US_CONFIG_DIR}/us_xpnhost_db.h
        ${US_CONFIG_DIR}/us_calibration_history.cpp
    LIBRARIES
        UltraScan3::Gui_Static
    INCLUDE_DIRECTORIES
        ${US_CONFIG_DIR}
        ${CMAKE_SOURCE_DIR}/programs
    LABELS
        programs;config;screenshot
)
# us_config.cpp also holds the program's main(). Rename it in this directory only.
set_source_files_properties(${US_CONFIG_DIR}/us_config.cpp PROPERTIES COMPILE_DEFINITIONS main=us_config_main)
