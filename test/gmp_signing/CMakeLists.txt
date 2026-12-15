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

# The commit proof on a disposable database loaded with us3_sql.  Skipped
# unless US3_TEST_GMP_DB_* name one; see db/test_gmp_signing_db.cpp.
add_executable(test_gmp_signing_db
        test_us_gmp_signing_main.cpp
        db/test_gmp_signing_db.cpp
        )
target_link_libraries(test_gmp_signing_db PRIVATE UltraScan3::GmpSigning_Static Qt::Gui gtest)
set_target_properties(test_gmp_signing_db PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_compile_definitions(test_gmp_signing_db PRIVATE GMP_SIGNING_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
        $<$<BOOL:${US3_GMP_QPDF_TARGET}>:US3_EXPECT_BASE_PDF>)
target_include_directories(test_gmp_signing_db PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# The program's end-to-end case, when the program is built (programs are added before test/).
if(TARGET us_gmp_sign)
    add_dependencies(test_gmp_signing_db us_gmp_sign)
    target_compile_definitions(test_gmp_signing_db PRIVATE US_GMP_SIGN_EXE="$<TARGET_FILE:us_gmp_sign>")
endif()
gtest_discover_tests(test_gmp_signing_db
        PROPERTIES
            LABELS gtest-db-gmp-signing
            TIMEOUT 1800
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
