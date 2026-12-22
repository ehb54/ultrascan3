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
    LIBRARIES
        UltraScan3::Gui_Static
    INCLUDE_DIRECTORIES
        ${US_CONFIG_DIR}
    LABELS
        programs;config
)
