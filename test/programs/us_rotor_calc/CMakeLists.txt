# us_rotor_calc's options and refusals.  No database.
if(TARGET us_rotor_calc)
    us3_add_gui_test(test_us_rotor_calc_cli
            SOURCES
                test_us_rotor_calc_cli.cpp
            LIBRARIES
                UltraScan3::Gui_Static
            LABELS
                programs
            )

    add_dependencies(test_us_rotor_calc_cli us_rotor_calc)

    target_compile_definitions(test_us_rotor_calc_cli PRIVATE
            US_ROTOR_CALC_EXE="$<TARGET_FILE:us_rotor_calc>")
else()
    message(STATUS
        "test: skipping test_us_rotor_calc_cli (us_rotor_calc is not built)")
endif()
