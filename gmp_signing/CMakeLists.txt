# UltraScan3 GMP signing library (us_gmp_signing)
#
# Signing a GMP report: the e-sign state, the archive, the rendering and the
# commit.  The desktop e-signer and the headless us_gmp_sign link it, so both
# sign the same way.  Utils and Qt Core, Gui and Print Support only; no
# widgets.  It is a static archive in two variants that follow utils: one over
# the shared utils library for the programs, and one over the static utils
# library for tests and static builds, so nothing links two copies of utils.

# qpdf appends signature pages to a base PDF report; see Us3GmpQpdf.cmake.
include(Us3GmpQpdf)
us3_find_gmp_qpdf()

file(GLOB GMP_SIGNING_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB GMP_SIGNING_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")

function(us3_add_gmp_signing target utils)
    add_library(${target} STATIC ${GMP_SIGNING_SOURCES} ${GMP_SIGNING_HEADERS})
    target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${target}
            PUBLIC
            ${utils}
            Qt::Core
            Qt::Gui
            Qt::PrintSupport
            LibArchive::LibArchive
            )
    if(US3_GMP_QPDF_TARGET)
        target_link_libraries(${target} PUBLIC ${US3_GMP_QPDF_TARGET})
        target_compile_definitions(${target} PRIVATE US3_HAVE_QPDF)
    endif()
    set_target_properties(${target} PROPERTIES
            POSITION_INDEPENDENT_CODE ON
            AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
            )
endfunction()

us3_add_gmp_signing(us_gmp_signing UltraScan3::Utils)
add_library(UltraScan3::GmpSigning ALIAS us_gmp_signing)

if(TARGET UltraScan3::Utils_Static)
    us3_add_gmp_signing(us_gmp_signing_static UltraScan3::Utils_Static)
    add_library(UltraScan3::GmpSigning_Static ALIAS us_gmp_signing_static)
endif()
