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
# Installed beside its libraries (/opt/ultrascan3/{bin,lib}); never search the build tree once installed.
# Run from the build tree with LD_LIBRARY_PATH naming the Qt libraries.
set_target_properties(us_optima_export PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
    BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/../lib" INSTALL_RPATH_USE_LINK_PATH OFF)
# us_revision.h gives the converter version its git revision
add_dependencies(us_optima_export us_version_headers)
