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

# The LIMS plugin's native directory and its tarball (Linux):
#   cmake --build <dir> --target us_gmp_sign_bundle
# writes <build>/gmp-sign-bundle/us_gmp_sign-native-linux-x86_64-<version>.tar.gz.
set(_us_gmp_sign_offscreen "")
foreach(_qt Qt6 Qt5)
    if(NOT _us_gmp_sign_offscreen AND TARGET ${_qt}::QOffscreenIntegrationPlugin)
        set(_us_gmp_sign_offscreen ${_qt}::QOffscreenIntegrationPlugin)
    endif()
endforeach()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _us_gmp_sign_offscreen)
    add_custom_target(us_gmp_sign_bundle
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:us_gmp_sign>
            -DPLATFORM=$<TARGET_FILE:${_us_gmp_sign_offscreen}>
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DOUT_DIR=${CMAKE_BINARY_DIR}/gmp-sign-bundle
            -DVERSION=${US3_VERSION}
            -P ${CMAKE_SOURCE_DIR}/admin/cmake/packaging/linux/GmpSignBundle.cmake
        DEPENDS us_gmp_sign
        VERBATIM)
endif()
