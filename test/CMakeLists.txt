# Shared Qt Test support; US3_GUI_TEST_MAIN creates a sandboxed QApplication.
add_library(us3_gui_test_support INTERFACE)
target_include_directories(us3_gui_test_support INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/common
        )
target_link_libraries(us3_gui_test_support INTERFACE
        Qt::Test
        Qt::Widgets
        )

function(us3_add_gui_test target)
    set(options)
    set(one_value_args)
    set(multi_value_args SOURCES LIBRARIES INCLUDE_DIRECTORIES LABELS)
    cmake_parse_arguments(TEST
            "${options}"
            "${one_value_args}"
            "${multi_value_args}"
            ${ARGN}
            )

    add_executable(${target} ${TEST_SOURCES})
    target_link_libraries(${target} PRIVATE
            us3_gui_test_support
            ${TEST_LIBRARIES}
            )

    if(TEST_INCLUDE_DIRECTORIES)
        target_include_directories(${target} PRIVATE
                ${TEST_INCLUDE_DIRECTORIES}
                )
    endif()

    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES
            LABELS "qtest;headless;${TEST_LABELS}"
            TIMEOUT 60
            ENVIRONMENT
                "QT_QPA_PLATFORM=offscreen;QT_OPENGL=software;LIBGL_ALWAYS_SOFTWARE=1"
            )
endfunction()

add_subdirectory(dependency_layers)  # No upward or circular dependencies between utils, gui and programs
add_subdirectory(utils)
add_subdirectory(calc)  # US_Calc unit tests, fixtures and legacy characterization

# GMP report signing (us_gmp_signing); DB-enabled builds only.
if(TARGET UltraScan3::GmpSigning_Static)
    add_subdirectory(gmp_signing)
endif()

# The manual GMP fit-meniscus decision in utils; DB-enabled builds only.
if(TARGET UltraScan3::Utils_Static AND NOT US3_NO_DB)
    add_subdirectory(gmp_fitmen)
    # The GMP import and edit stages of us_gmp_autoflow.
    add_subdirectory(gmp_autoflow)
endif()

# GUI tests require the DB-enabled GUI library; NO_DB builds run utils tests.
if(TARGET UltraScan3::Gui_Static)
    add_subdirectory(gui)
    add_subdirectory(programs)
else()
    message(STATUS "test: skipping GUI and program tests (no UltraScan3::Gui_Static in this variant)")
endif()

# us_mpi_analysis regression tests need the MPI program (NO_DB/HPC builds).
if(TARGET us_mpi_analysis)
    add_subdirectory(mpi_analysis)
endif()
