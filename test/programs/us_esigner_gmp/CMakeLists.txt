# test/programs/us_esigner_gmp/CMakeLists.txt
# The test profile does not build the programs, so compiles the source.

set(US_ESIGNER_DIR ${CMAKE_SOURCE_DIR}/programs/us_esigner_gmp)

us3_add_gui_test(test_us_esigner_operator_gui
        SOURCES
            test_us_esigner_operator_gui.cpp
            ${US_ESIGNER_DIR}/us_esigner_gmp.cpp
        LIBRARIES
            UltraScan3::Gui_Static
            GTest::gmock
        INCLUDE_DIRECTORIES
            ${CMAKE_SOURCE_DIR}/programs
            ${CMAKE_SOURCE_DIR}/test/utils/mock
            ${CMAKE_CURRENT_SOURCE_DIR}/..
            ${US_ESIGNER_DIR}
        LABELS
            programs
        )
