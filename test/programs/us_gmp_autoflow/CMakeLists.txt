# How us_gmp_autoflow reads its request, run as a process.
if(TARGET us_gmp_autoflow)
    include(GoogleTest)
    add_executable(test_us_gmp_autoflow_cli test_us_gmp_autoflow_cli.cpp)
    target_link_libraries(test_us_gmp_autoflow_cli PRIVATE Qt::Core gtest gtest_main)
    set_target_properties(test_us_gmp_autoflow_cli PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_dependencies(test_us_gmp_autoflow_cli us_gmp_autoflow)
    target_compile_definitions(test_us_gmp_autoflow_cli PRIVATE
            US_GMP_AUTOFLOW_EXE="$<TARGET_FILE:us_gmp_autoflow>")
    gtest_discover_tests(test_us_gmp_autoflow_cli
            PROPERTIES LABELS "programs" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)
else()
    message(STATUS "test: skipping test_us_gmp_autoflow_cli (us_gmp_autoflow is not built)")
endif()
