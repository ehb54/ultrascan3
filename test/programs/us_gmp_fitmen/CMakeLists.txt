# How us_gmp_fitmen reads its request, run as a process.
if(TARGET us_gmp_fitmen)
    include(GoogleTest)
    add_executable(test_us_gmp_fitmen_cli test_us_gmp_fitmen_cli.cpp)
    target_link_libraries(test_us_gmp_fitmen_cli PRIVATE Qt::Core gtest gtest_main)
    set_target_properties(test_us_gmp_fitmen_cli PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_dependencies(test_us_gmp_fitmen_cli us_gmp_fitmen)
    target_compile_definitions(test_us_gmp_fitmen_cli PRIVATE
            US_GMP_FITMEN_EXE="$<TARGET_FILE:us_gmp_fitmen>")
    gtest_discover_tests(test_us_gmp_fitmen_cli
            PROPERTIES LABELS "programs" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)
else()
    message(STATUS "test: skipping test_us_gmp_fitmen_cli (us_gmp_fitmen is not built)")
endif()
