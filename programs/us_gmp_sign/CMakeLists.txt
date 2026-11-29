# us_gmp_sign signs a GMP report for the LIMS GMP Reports plugin.  It renders
# with Qt Gui on the offscreen platform and needs no widgets.

add_executable(us_gmp_sign
    ${CMAKE_CURRENT_SOURCE_DIR}/us_gmp_sign.cpp
)

target_link_libraries(us_gmp_sign
    PRIVATE
        UltraScan3::GmpSigning
        UltraScan3::Utils
        Qt::Gui
)
set_target_properties(us_gmp_sign PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
