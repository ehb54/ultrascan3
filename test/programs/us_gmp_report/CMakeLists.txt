# The us_gmp_report program contract, run as a process: --version and --self-test.
if(TARGET us_gmp_report)
    include(GoogleTest)
    add_executable(test_us_gmp_report_cli test_us_gmp_report_cli.cpp)
    target_link_libraries(test_us_gmp_report_cli PRIVATE Qt::Core gtest gtest_main)
    set_target_properties(test_us_gmp_report_cli PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_dependencies(test_us_gmp_report_cli us_gmp_report)
    # The DejaVu fonts the renderer pins, for a bundle the self-test passes.
    find_path(US3_TEST_DEJAVU_DIR DejaVuSansMono.ttf
              PATHS /usr/share/fonts/truetype/dejavu /usr/share/fonts/dejavu-sans-mono-fonts
                    /usr/share/fonts/dejavu /opt/homebrew/share/fonts /usr/local/share/fonts
              NO_DEFAULT_PATH)
    target_compile_definitions(test_us_gmp_report_cli PRIVATE
            US_GMP_REPORT_EXE="$<TARGET_FILE:us_gmp_report>"
            $<$<BOOL:${US3_TEST_DEJAVU_DIR}>:US3_TEST_DEJAVU_DIR="${US3_TEST_DEJAVU_DIR}">
            $<$<BOOL:${US3_GMP_QPDF_TARGET}>:US3_EXPECT_BASE_PDF>)
    gtest_discover_tests(test_us_gmp_report_cli
            PROPERTIES LABELS "programs;gmp-signing" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)
else()
    message(STATUS "test: skipping test_us_gmp_report_cli (us_gmp_report is not built)")
endif()
