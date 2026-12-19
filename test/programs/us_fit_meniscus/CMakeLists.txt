# Header-only logic of US_FitMeniscus / US_Analysis_auto: reading of the fit tables and the rule for a usable
# 2nd order fit (programs/us_fit_meniscus/us_fit_meniscus_table.h).  Hermetic: no database and no display.
# UltraScan3::Utils_Static is needed by US3_GUI_TEST_MAIN (US_Settings), not by the code under test.
us3_add_gui_test(test_us_fit_meniscus_table
        SOURCES
            test_us_fit_meniscus_table.cpp
        LIBRARIES
            UltraScan3::Utils_Static
        INCLUDE_DIRECTORIES
            ${CMAKE_SOURCE_DIR}/programs/us_fit_meniscus
        LABELS
            programs;fit-meniscus
        )
