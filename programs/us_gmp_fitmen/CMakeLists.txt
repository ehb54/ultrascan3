# us_gmp_fitmen previews and applies a manual GMP fit-meniscus decision.  It
# needs no widgets and no display.

add_executable(us_gmp_fitmen
    ${CMAKE_CURRENT_SOURCE_DIR}/us_gmp_fitmen.cpp
)

target_link_libraries(us_gmp_fitmen
    PRIVATE
        UltraScan3::GmpAnalysis
        UltraScan3::Utils
        Qt::Core
)
set_target_properties(us_gmp_fitmen PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
