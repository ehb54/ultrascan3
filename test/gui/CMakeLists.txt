us3_add_gui_test(test_us_dialog_controls
        SOURCES
            test_us_dialog_controls.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_editor_gui
        SOURCES
            test_us_editor_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_gui_util_svg
        SOURCES
            test_us_gui_util_svg.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_gui_test_isolation
        SOURCES
            test_us_gui_test_isolation.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_widgets_counter
        SOURCES
            test_us_widgets_counter.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

# A program for the termination test to run with and without a window.
add_executable(us3_window_child
        ${CMAKE_SOURCE_DIR}/test/common/us3_window_child.cpp
        )
target_link_libraries(us3_window_child PRIVATE
        UltraScan3::Gui_Static
        Qt::Widgets
        )

us3_add_gui_test(test_us_termination_gui
        SOURCES
            test_us_termination_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )
add_dependencies(test_us_termination_gui us3_window_child)
target_compile_definitions(test_us_termination_gui PRIVATE
        US3_WINDOW_CHILD_EXE="$<TARGET_FILE:us3_window_child>")

us3_add_gui_test(test_us_notify_gui
        SOURCES
            test_us_notify_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_distrib_stick_gui
        SOURCES
            test_us_distrib_stick_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_newest_record_gui
        SOURCES
            test_us_newest_record_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_passwd_gui
        SOURCES
            test_us_passwd_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_buffer_calc_gui
        SOURCES
            test_us_buffer_calc_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_buffer_gui
        SOURCES
            test_us_buffer_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

us3_add_gui_test(test_us_investigator_gui
        SOURCES
            test_us_investigator_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

# Skips without a server; run_buffer_auth_live.sh provides a disposable one.
us3_add_gui_test(test_us_buffer_auth_live
        SOURCES
            test_us_buffer_auth_live.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )

# Skips without a server; test/utils/run_person_verifier_live.sh provides one.
us3_add_gui_test(test_us_database_setup_live
        SOURCES
            test_us_database_setup_live.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_config/us_database.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )
target_include_directories(test_us_database_setup_live PRIVATE ${CMAKE_SOURCE_DIR}/programs/us_config)

# Needs no server: the window is answered at the warning and the password box.
us3_add_gui_test(test_us_database_sign_in_warning_gui
        SOURCES
            test_us_database_sign_in_warning_gui.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_config/us_database.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )
target_include_directories(test_us_database_sign_in_warning_gui PRIVATE ${CMAKE_SOURCE_DIR}/programs/us_config)

# The import window's desktop Save; disk_run_fixture writes the run it loads.
us3_add_gui_test(test_us_convert_gui_save
        SOURCES
            test_us_convert_gui_save.cpp
            ${CMAKE_SOURCE_DIR}/test/utils/support/disk_run_fixture.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        INCLUDE_DIRECTORIES
            ${CMAKE_SOURCE_DIR}/test/utils/support
        LABELS
            gui
        )

us3_add_gui_test(test_us_shared_memory_gui
        SOURCES
            test_us_shared_memory_gui.cpp
        LIBRARIES
            UltraScan3::Gui_Static
        LABELS
            gui
        )
set_tests_properties(test_us_shared_memory_gui PROPERTIES TIMEOUT 180)
