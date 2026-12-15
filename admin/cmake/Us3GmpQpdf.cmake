# qpdf for the GMP signing library: base PDF reports append their signature
# pages with it.  It is required unless US3_GMP_BASE_PDF is turned off, in
# which case the library signs only re-rendered reports.  EL packages ship
# only pkg-config data for it; Homebrew and vcpkg also ship a CMake package.
#
# Sets US3_GMP_QPDF_TARGET to the imported target, or "" when turned off.

option(US3_GMP_BASE_PDF "Sign base PDF GMP reports (requires qpdf)" ON)

function(us3_find_gmp_qpdf)
    set(target "")
    if(US3_GMP_BASE_PDF)
        find_package(qpdf CONFIG QUIET)
        if(TARGET qpdf::libqpdf)
            # Global, as the programs and tests link it through the library.
            set_target_properties(qpdf::libqpdf PROPERTIES IMPORTED_GLOBAL TRUE)
            set(target qpdf::libqpdf)
        else()
            find_package(PkgConfig QUIET)
            if(PkgConfig_FOUND)
                pkg_check_modules(QPDF QUIET IMPORTED_TARGET GLOBAL libqpdf)
                if(QPDF_FOUND)
                    set(target PkgConfig::QPDF)
                endif()
            endif()
        endif()
        if(NOT target)
            message(FATAL_ERROR
                "qpdf (libqpdf) is required to sign base PDF GMP reports.  Install it "
                "(vcpkg port qpdf, EL qpdf-devel, Debian libqpdf-dev, Homebrew qpdf), "
                "or configure with -DUS3_GMP_BASE_PDF=OFF for a build that refuses those reports.")
        endif()
        message(STATUS "GMP signing: base PDF reports with ${target}")
    else()
        message(STATUS "GMP signing: base PDF reports turned off (US3_GMP_BASE_PDF=OFF)")
    endif()
    # The tests read it to know what this build signs.
    set(US3_GMP_QPDF_TARGET "${target}" CACHE INTERNAL "qpdf target of the GMP signing library")
endfunction()
