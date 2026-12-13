# us_optima_export converts one Optima run to .auc and time-state files as the
# GMP live update does.  It needs no widgets and no display.

add_executable(us_optima_export
    ${CMAKE_CURRENT_SOURCE_DIR}/us_optima_export_main.cpp
)

target_link_libraries(us_optima_export
    PRIVATE
        UltraScan3::Utils
        Qt::Core
        Qt::Sql
)
set_target_properties(us_optima_export PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
# us_revision.h gives the converter version its git revision
add_dependencies(us_optima_export us_version_headers)
