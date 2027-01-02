# The test profile does not configure programs/, so take the FE match library
# from its own directory.
if(NOT TARGET us_fematch_lib)
    if(NOT TARGET us_program_common)
        add_library(us_program_common INTERFACE)
        target_link_libraries(us_program_common INTERFACE UltraScan3::Gui_Static)
        target_include_directories(us_program_common INTERFACE ${CMAKE_SOURCE_DIR}/programs)
    endif()
    if(NOT TARGET us_programs_analysis)
        add_library(us_programs_analysis INTERFACE)
    endif()
    add_subdirectory(${CMAKE_SOURCE_DIR}/programs/us_fematch
            ${CMAKE_CURRENT_BINARY_DIR}/us_fematch EXCLUDE_FROM_ALL)
endif()

us3_add_gui_test(test_us_fematch_simulation_failed_gui
        SOURCES test_us_fematch_simulation_failed_gui.cpp
        LIBRARIES us_fematch_lib
        LABELS programs;analysis
        )
