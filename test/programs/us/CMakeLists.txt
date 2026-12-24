set(US_DIR ${CMAKE_SOURCE_DIR}/programs/us)

us3_add_gui_test(test_us_launcher_addresses
    SOURCES
        test_us_launcher_addresses.cpp
        ${US_DIR}/us.cpp
        ${US_DIR}/us.h
        ${US_DIR}/us_win_data.cpp
        ${US_DIR}/us_win_data.h
    LIBRARIES
        UltraScan3::Gui_Static
    INCLUDE_DIRECTORIES
        ${US_DIR}
        ${CMAKE_BINARY_DIR}
    LABELS
        programs;us
)
# us.cpp also holds the program's main().
set_source_files_properties(${US_DIR}/us.cpp PROPERTIES COMPILE_DEFINITIONS main=us_program_main)
add_dependencies(test_us_launcher_addresses us_version_headers)
