# Unit tests of the GMP signing library (us_gmp_signing).  No database: the
# store is the in-memory fake.  Rendering uses the offscreen platform.

include(GoogleTest)

file(GLOB GMP_SIGNING_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_us_gmp_*.cpp")

add_executable(test_us_gmp_signing
        test_us_gmp_signing_main.cpp
        ${GMP_SIGNING_TEST_SOURCES}
        )
target_link_libraries(test_us_gmp_signing PRIVATE UltraScan3::GmpSigning_Static Qt::Gui gtest)
set_target_properties(test_us_gmp_signing PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_compile_definitions(test_us_gmp_signing PRIVATE GMP_SIGNING_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
        $<$<BOOL:${US3_GMP_QPDF_TARGET}>:US3_EXPECT_BASE_PDF>)
target_include_directories(test_us_gmp_signing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
gtest_discover_tests(test_us_gmp_signing
        PROPERTIES
            LABELS gtest-unit-gmp-signing
            TIMEOUT 60
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        DISCOVERY_TIMEOUT 60
        )

# Configuring without qpdf fails unless base PDF signing is turned off.
foreach(case required off)
    add_test(NAME gmp_signing_qpdf_${case}
             COMMAND ${CMAKE_COMMAND} -DCASE=${case} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/qpdf-configure
                     -DBINARY=${CMAKE_CURRENT_BINARY_DIR}/qpdf-configure-${case} -DUS3_SOURCE_DIR=${CMAKE_SOURCE_DIR}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/qpdf-configure/check.cmake)
    set_tests_properties(gmp_signing_qpdf_${case} PROPERTIES LABELS gtest-unit-gmp-signing)
endforeach()
