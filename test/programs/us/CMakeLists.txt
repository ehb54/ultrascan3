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
target_compile_definitions(test_us_launcher_addresses PRIVATE US_WIN_NO_MAIN)
add_dependencies(test_us_launcher_addresses us_version_headers)

# The launcher starts bin/<program> next to itself, so the test and a stand-in
# program get a folder of their own.
set(us_win_test_dir "${CMAKE_CURRENT_BINARY_DIR}/launcher/$<CONFIG>")

add_executable(us_win_test_child
        ${CMAKE_SOURCE_DIR}/test/common/us3_window_child.cpp
        )
target_link_libraries(us_win_test_child PRIVATE
        UltraScan3::Gui_Static
        Qt::Widgets
        )
set_target_properties(us_win_test_child PROPERTIES
        OUTPUT_NAME us_edit
        RUNTIME_OUTPUT_DIRECTORY "${us_win_test_dir}/bin"
        MACOSX_BUNDLE TRUE
        )

us3_add_gui_test(test_us_win_close_gui
        SOURCES
            test_us_win_close_gui.cpp
            ${CMAKE_SOURCE_DIR}/programs/us/us.cpp
            ${CMAKE_SOURCE_DIR}/programs/us/us_win_data.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        INCLUDE_DIRECTORIES
            ${CMAKE_SOURCE_DIR}/programs/us
            ${CMAKE_BINARY_DIR}
        LABELS
            programs
        )
set_target_properties(test_us_win_close_gui PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${us_win_test_dir}"
        )
target_compile_definitions(test_us_win_close_gui PRIVATE US_WIN_NO_MAIN)
add_dependencies(test_us_win_close_gui us_win_test_child us_version_headers)

# One case waits the launcher's 15 seconds for a program that stays open.
set_tests_properties(test_us_win_close_gui PROPERTIES TIMEOUT 180)
