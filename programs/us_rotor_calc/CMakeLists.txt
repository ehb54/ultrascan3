# us_rotor_calc calculates a rotor calibration from an experiment in the database.  It
# needs no widgets and no display.

add_executable(us_rotor_calc
    ${CMAKE_CURRENT_SOURCE_DIR}/us_rotor_calc.cpp
)

target_link_libraries(us_rotor_calc
    PRIVATE
        UltraScan3::Utils
        Qt::Core
)
set_target_properties(us_rotor_calc PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
