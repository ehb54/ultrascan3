# us_gmp_autoflow prepares and saves the GMP import and edit stages of a run.  It
# needs no widgets and no display.

add_executable(us_gmp_autoflow
    ${CMAKE_CURRENT_SOURCE_DIR}/us_gmp_autoflow.cpp
)

target_link_libraries(us_gmp_autoflow
    PRIVATE
        UltraScan3::Utils
        Qt::Core
)
set_target_properties(us_gmp_autoflow PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
