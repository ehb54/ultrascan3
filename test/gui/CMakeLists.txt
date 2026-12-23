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

us3_add_gui_test(test_us_registration_network
        SOURCES
            test_us_registration_network.cpp
        LIBRARIES
            UltraScan3::Gui_Static
            OpenSSL::Crypto
        LABELS
            gui
        )
