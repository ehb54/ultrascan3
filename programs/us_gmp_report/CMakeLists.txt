# us_gmp_report renders a GMP report from its captured bundle.  It renders
# with Qt Gui on the offscreen platform and needs no widgets or database.

add_executable(us_gmp_report
    ${CMAKE_CURRENT_SOURCE_DIR}/us_gmp_report.cpp
)

target_link_libraries(us_gmp_report
    PRIVATE
        UltraScan3::GmpSigning
        UltraScan3::Utils
        Qt::Gui
)
set_target_properties(us_gmp_report PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
