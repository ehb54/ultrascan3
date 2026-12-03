# us_reporter_historical

add_executable(us_reporter_historical
        us_reporter_historical_main.cpp
        )

set_target_properties(us_reporter_historical PROPERTIES
        OUTPUT_NAME us_reporter_historical
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
        )

target_link_libraries(us_reporter_historical PRIVATE
        us_program_common
        us_reporter_gmp_lib
        )

install(TARGETS us_reporter_historical
        RUNTIME DESTINATION bin
        COMPONENT Programs
        )

message(STATUS "Created: us_reporter_historical")
