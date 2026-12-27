# The GMP audit trail: what its panel and PDF say about a run's recorded events
set(US_AUDIT_TRAIL_DIR ${CMAKE_SOURCE_DIR}/programs/us_audit_trail_gmp)

us3_add_gui_test(test_us_audit_trail_gmp
        SOURCES
            test_us_audit_trail_gmp.cpp
            ${US_AUDIT_TRAIL_DIR}/us_audit_trail_gmp.cpp
            ${US_AUDIT_TRAIL_DIR}/us_audit_trail_gmp.h
        LIBRARIES
            UltraScan3::Gui_Static
        INCLUDE_DIRECTORIES
            ${US_AUDIT_TRAIL_DIR}
        LABELS
            programs;gmp
        )
