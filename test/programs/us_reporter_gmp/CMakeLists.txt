# The test profile does not configure programs/, so take the libraries of the
# reporter from their own directories.
if(NOT TARGET us_reporter_gmp_lib)
    if(NOT TARGET us_program_common)
        add_library(us_program_common INTERFACE)
        target_link_libraries(us_program_common INTERFACE UltraScan3::Gui_Static)
        target_include_directories(us_program_common INTERFACE ${CMAKE_SOURCE_DIR}/programs)
    endif()
    foreach(area results analysis gmp)
        if(NOT TARGET us_programs_${area})
            add_library(us_programs_${area} INTERFACE)
        endif()
    endforeach()
    if(NOT TARGET us_edited_data_loaders_lib)
        add_library(us_edited_data_loaders_lib STATIC
                ${CMAKE_SOURCE_DIR}/programs/us_edited_data_loaders.cpp
                ${CMAKE_SOURCE_DIR}/programs/us_edited_data_loaders.h)
        target_link_libraries(us_edited_data_loaders_lib PUBLIC us_program_common)
    endif()
    foreach(program us_abde us_ddist_combine us_integral us_pseudo3d_combine us_reporter_gmp)
        if(NOT TARGET ${program}_lib)
            add_subdirectory(${CMAKE_SOURCE_DIR}/programs/${program}
                    ${CMAKE_CURRENT_BINARY_DIR}/${program} EXCLUDE_FROM_ALL)
        endif()
    endforeach()
endif()

# The GMP report's section on who did what during a run
us3_add_gui_test(test_us_reporter_gmp_events
        SOURCES test_us_reporter_gmp_events.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )

# Which sections, scans, triples and ranges the report shows
us3_add_gui_test(test_us_reporter_gmp_sections
        SOURCES test_us_reporter_gmp_sections.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )

# What the report says about results: targets, averages, missing and failed analyses
us3_add_gui_test(test_us_reporter_gmp_results
        SOURCES test_us_reporter_gmp_results.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )

# Saving the report: stored with its run moved on, or nothing changed
us3_add_gui_test(test_us_reporter_gmp_save
        SOURCES test_us_reporter_gmp_save.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )

# What the report takes from the database: records, stages, solutions and models
us3_add_gui_test(test_us_reporter_gmp_records
        SOURCES test_us_reporter_gmp_records.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )

# What a user can choose for the report, and the run and models it is made from
us3_add_gui_test(test_us_reporter_gmp_choices
        SOURCES test_us_reporter_gmp_choices.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )

# The report's printed sections, the checks on its run, and a triple's simulation
us3_add_gui_test(test_us_reporter_gmp_document
        SOURCES test_us_reporter_gmp_document.cpp
        LIBRARIES us_reporter_gmp_lib
        LABELS programs;gmp
        )
