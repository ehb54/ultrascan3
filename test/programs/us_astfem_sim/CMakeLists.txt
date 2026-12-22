# Tests for the ASTFEM simulator and its supporting data transforms.
us3_add_gui_test(test_us_astfem_clipdata_gui
        SOURCES
            test_us_astfem_clipdata_gui.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim/us_clipdata.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim/us_clipdata.h
        LIBRARIES
            UltraScan3::Gui_Static
        INCLUDE_DIRECTORIES
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim
        LABELS
            programs;simulation
        )

us3_add_gui_test(test_us_astfem_cosed_gui
        SOURCES
            test_us_astfem_cosed_gui.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim/us_astfem_sim.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim/us_astfem_sim.h
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim/us_clipdata.cpp
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim/us_clipdata.h
        LIBRARIES
            UltraScan3::Gui_Static
        INCLUDE_DIRECTORIES
            ${CMAKE_SOURCE_DIR}/programs
            ${CMAKE_SOURCE_DIR}/programs/us_astfem_sim
        LABELS
            programs;simulation;headless
        )

target_compile_definitions(test_us_astfem_cosed_gui PRIVATE
        US3_SOURCE_ETC_DIR="${CMAKE_SOURCE_DIR}/etc")

# Persistence tests require the simulator and input-generator executables,
# and the local-only dev license header, which is not in the repository.
if(TARGET us_astfem_sim AND TARGET us_sim_inputs_gen
        AND EXISTS "${CMAKE_SOURCE_DIR}/test/common/us3_dev_license.h")
    us3_add_gui_test(test_us_astfem_persist_gui
            SOURCES
                test_us_astfem_persist_gui.cpp
            LIBRARIES
                UltraScan3::Gui_Static
            LABELS
                programs;simulation;headless
            )

    add_dependencies(test_us_astfem_persist_gui us_astfem_sim us_sim_inputs_gen)

    target_compile_definitions(test_us_astfem_persist_gui PRIVATE
            US_ASTFEM_SIM_EXE="$<TARGET_FILE:us_astfem_sim>"
            US_SIM_INPUTS_GEN_EXE="$<TARGET_FILE:us_sim_inputs_gen>")

    # It runs a real simulation in a child process.
    set_tests_properties(test_us_astfem_persist_gui PROPERTIES TIMEOUT 600)

    us3_add_gui_test(test_us_astfem_reproducibility_gui
            SOURCES
                test_us_astfem_reproducibility_gui.cpp
            LIBRARIES
                UltraScan3::Gui_Static
            LABELS
                programs;simulation;headless
            )

    add_dependencies(test_us_astfem_reproducibility_gui us_astfem_sim us_sim_inputs_gen)

    target_compile_definitions(test_us_astfem_reproducibility_gui PRIVATE
            US_ASTFEM_SIM_EXE="$<TARGET_FILE:us_astfem_sim>"
            US_SIM_INPUTS_GEN_EXE="$<TARGET_FILE:us_sim_inputs_gen>")

    # It runs two real simulations in child processes.
    set_tests_properties(test_us_astfem_reproducibility_gui PROPERTIES TIMEOUT 600)

    us3_add_gui_test(test_us_astfem_optics_gui
            SOURCES
                test_us_astfem_optics_gui.cpp
            LIBRARIES
                UltraScan3::Gui_Static
            LABELS
                programs;simulation;headless
            )

    add_dependencies(test_us_astfem_optics_gui us_astfem_sim us_sim_inputs_gen)

    target_compile_definitions(test_us_astfem_optics_gui PRIVATE
            US_ASTFEM_SIM_EXE="$<TARGET_FILE:us_astfem_sim>"
            US_SIM_INPUTS_GEN_EXE="$<TARGET_FILE:us_sim_inputs_gen>")

    # It runs several real simulations in child processes.
    set_tests_properties(test_us_astfem_optics_gui PROPERTIES TIMEOUT 900)
else()
    message(STATUS
        "test: skipping test_us_astfem_persist_gui, test_us_astfem_reproducibility_gui "
        "and test_us_astfem_optics_gui (simulator programs are not built, or "
        "test/common/us3_dev_license.h is not present)")
endif()
