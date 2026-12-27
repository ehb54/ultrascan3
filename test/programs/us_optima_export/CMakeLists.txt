# How us_optima_export reads its request, run as a process.
if(TARGET us_optima_export)
    include(GoogleTest)
    add_executable(test_us_optima_export_cli test_us_optima_export_cli.cpp)
    target_link_libraries(test_us_optima_export_cli PRIVATE Qt::Core gtest gtest_main)
    set_target_properties(test_us_optima_export_cli PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_dependencies(test_us_optima_export_cli us_optima_export)
    target_compile_definitions(test_us_optima_export_cli PRIVATE
            US_OPTIMA_EXPORT_EXE="$<TARGET_FILE:us_optima_export>"
            US_OPTIMA_EXPORT_LIBS="$<TARGET_FILE_DIR:UltraScan3::Utils>:$<TARGET_FILE_DIR:Qt::Core>")
    gtest_discover_tests(test_us_optima_export_cli
            PROPERTIES LABELS "programs" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)
else()
    message(STATUS "test: skipping test_us_optima_export_cli (us_optima_export is not built)")
endif()
