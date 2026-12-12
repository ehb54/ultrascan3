# Unit tests of the GMP analysis library (us_gmp_analysis).  No database.

include(GoogleTest)

file(GLOB GMP_ANALYSIS_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_us_gmp_fitmen_*.cpp")

add_executable(test_us_gmp_analysis
        test_us_gmp_analysis_main.cpp
        ${GMP_ANALYSIS_TEST_SOURCES}
        )
target_link_libraries(test_us_gmp_analysis PRIVATE UltraScan3::GmpAnalysis_Static gtest)
set_target_properties(test_us_gmp_analysis PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
gtest_discover_tests(test_us_gmp_analysis
        PROPERTIES
            LABELS gtest-unit-gmp-analysis
            TIMEOUT 60
        DISCOVERY_TIMEOUT 60
        )

# The commit on a disposable database loaded with us3_sql.  Skipped unless
# US3_TEST_GMP_DB_* name one; see db/test_gmp_fitmen_db.cpp.
add_executable(test_gmp_fitmen_db
        test_us_gmp_analysis_main.cpp
        db/test_gmp_fitmen_db.cpp
        )
target_link_libraries(test_gmp_fitmen_db PRIVATE UltraScan3::GmpAnalysis_Static gtest)
set_target_properties(test_gmp_fitmen_db PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(TARGET us_gmp_fitmen)
    add_dependencies(test_gmp_fitmen_db us_gmp_fitmen)
    target_compile_definitions(test_gmp_fitmen_db PRIVATE US_GMP_FITMEN_EXE="$<TARGET_FILE:us_gmp_fitmen>")
endif()
gtest_discover_tests(test_gmp_fitmen_db
        PROPERTIES
            LABELS gtest-db-gmp-analysis
            TIMEOUT 1800
        DISCOVERY_TIMEOUT 60
        )
