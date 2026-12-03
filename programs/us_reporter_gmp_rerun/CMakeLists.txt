# us_reporter_gmp_rerun

add_executable(us_reporter_gmp_rerun
        us_reporter_gmp_rerun_main.cpp
        )

set_target_properties(us_reporter_gmp_rerun PROPERTIES
        OUTPUT_NAME us_reporter_gmp_rerun
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
        )

target_link_libraries(us_reporter_gmp_rerun PRIVATE
        us_program_common
        us_reporter_gmp_lib
        )

install(TARGETS us_reporter_gmp_rerun
        RUNTIME DESTINATION bin
        COMPONENT Programs
        )

message(STATUS "Created: us_reporter_gmp_rerun")
