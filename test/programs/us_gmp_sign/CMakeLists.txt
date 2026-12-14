# The us_gmp_sign program contract, run as a process.  The database cases run
# when US3_TEST_GMP_DB_* name a database loaded with us3_sql; see
# test/gmp_signing/db/test_gmp_signing_db.cpp.
if(TARGET us_gmp_sign)
    include(GoogleTest)
    add_executable(test_us_gmp_sign_cli test_us_gmp_sign_cli.cpp)
    target_link_libraries(test_us_gmp_sign_cli PRIVATE Qt::Core gtest gtest_main)
    set_target_properties(test_us_gmp_sign_cli PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_dependencies(test_us_gmp_sign_cli us_gmp_sign)
    target_compile_definitions(test_us_gmp_sign_cli PRIVATE
            US_GMP_SIGN_EXE="$<TARGET_FILE:us_gmp_sign>"
            $<$<BOOL:${US3_GMP_QPDF_TARGET}>:US3_EXPECT_BASE_PDF>)
    gtest_discover_tests(test_us_gmp_sign_cli
            PROPERTIES LABELS "programs;gmp-signing" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)
else()
    message(STATUS "test: skipping test_us_gmp_sign_cli (us_gmp_sign is not built)")
endif()
