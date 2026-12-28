# Unit tests of the manual GMP fit-meniscus decision.  No database.

include(GoogleTest)

file(GLOB GMP_FITMEN_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_us_gmp_fitmen_*.cpp")

add_executable(test_us_gmp_fitmen
        test_gmp_fitmen_main.cpp
        ${GMP_FITMEN_TEST_SOURCES}
        )
target_link_libraries(test_us_gmp_fitmen PRIVATE UltraScan3::Utils_Static gtest)
set_target_properties(test_us_gmp_fitmen PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
gtest_discover_tests(test_us_gmp_fitmen
        PROPERTIES
            LABELS gtest-unit-gmp-fitmen
            TIMEOUT 60
        DISCOVERY_TIMEOUT 60
        )
