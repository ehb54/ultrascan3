# Tests for us_pcsa:  the alpha scan dialog.  The test profile does not build
# the programs, so the test compiles the us_pcsa sources it uses.
set(US_PCSA_DIR ${CMAKE_SOURCE_DIR}/programs/us_pcsa)

us3_add_gui_test(test_us_pcsa_rpscan_gui
        SOURCES
            test_us_pcsa_rpscan_gui.cpp
            ${US_PCSA_DIR}/us_rpscan.cpp
            ${US_PCSA_DIR}/us_rpscan.h
            ${US_PCSA_DIR}/us_worker_pc.cpp
            ${US_PCSA_DIR}/us_worker_pc.h
        LIBRARIES
            UltraScan3::Gui_Static
        INCLUDE_DIRECTORIES
            ${US_PCSA_DIR}
        LABELS
            programs;analysis
        )

set_tests_properties(test_us_pcsa_rpscan_gui PROPERTIES TIMEOUT 120)
