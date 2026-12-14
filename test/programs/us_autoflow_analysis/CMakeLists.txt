# The test profile does not configure programs/, so take the libraries of the
# autoflow analysis from their own directories.
if(NOT TARGET us_autoflow_analysis_lib)
    if(NOT TARGET us_program_common)
        add_library(us_program_common INTERFACE)
        target_link_libraries(us_program_common INTERFACE UltraScan3::Gui_Static)
        target_include_directories(us_program_common INTERFACE ${CMAKE_SOURCE_DIR}/programs)
    endif()
    foreach(area data analysis gmp)
        if(NOT TARGET us_programs_${area})
            add_library(us_programs_${area} INTERFACE)
        endif()
    endforeach()
    add_library(us_edited_data_loaders_lib STATIC
            ${CMAKE_SOURCE_DIR}/programs/us_edited_data_loaders.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_edited_data_loaders.h)
    target_link_libraries(us_edited_data_loaders_lib PUBLIC us_program_common)
    foreach(program us_2dsa us_abde us_edit us_fit_meniscus us_mwl_species_fit us_mwl_species_sim us_autoflow_analysis)
        add_subdirectory(${CMAKE_SOURCE_DIR}/programs/${program}
                ${CMAKE_CURRENT_BINARY_DIR}/${program} EXCLUDE_FROM_ALL)
    endforeach()
endif()

us3_add_gui_test(test_us_autoflow_profile_refusal_gui
        SOURCES test_us_autoflow_profile_refusal_gui.cpp
        LIBRARIES us_autoflow_analysis_lib
        LABELS programs;autoflow
        )
