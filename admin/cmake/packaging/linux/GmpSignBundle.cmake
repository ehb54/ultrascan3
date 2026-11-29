# GmpSignBundle.cmake -- stage us_gmp_sign as the LIMS GMP Reports plugin's
# native directory and pack it.  Run with cmake -P (target us_gmp_sign_bundle):
#
#   EXE          the built us_gmp_sign
#   PLATFORM     the Qt offscreen platform plugin (libqoffscreen.so)
#   SOURCE_DIR   the source tree (for etc/mysql/ca-cert.pem)
#   OUT_DIR      where native/linux-x86_64 and the tarball are written
#   VERSION      the UltraScan version, in the tarball name
#   FONT_DIR     optional: TrueType fonts to bundle (default: DejaVu from the build host)
#
# The directory, as the plugin installs it:
#
#   native/linux-x86_64/
#     bin/us_gmp_sign
#     lib/             every shared library it and the plugin load, except glibc's
#     plugins/platforms/libqoffscreen.so
#     fonts/           the fonts it renders with, and fonts.conf naming only them
#     etc/mysql/ca-cert.pem
#     manifest.sha256  "<sha256>  <path>" for every other file; --self-test checks it
#
# Only glibc and the dynamic loader come from the host, so a build on the OL8
# toolchain runs on OL10, which has a newer glibc.

cmake_minimum_required(VERSION 3.21)

foreach(var EXE PLATFORM SOURCE_DIR OUT_DIR VERSION)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "GmpSignBundle: ${var} is required")
    endif()
endforeach()

find_program(PATCHELF patchelf REQUIRED)

set(stage "${OUT_DIR}/native/linux-x86_64")
file(REMOVE_RECURSE "${OUT_DIR}/native")
file(MAKE_DIRECTORY "${stage}/bin" "${stage}/lib" "${stage}/plugins/platforms" "${stage}/fonts" "${stage}/etc/mysql")

file(COPY "${EXE}" DESTINATION "${stage}/bin")
file(COPY "${PLATFORM}" DESTINATION "${stage}/plugins/platforms")
file(COPY "${SOURCE_DIR}/etc/mysql/ca-cert.pem" DESTINATION "${stage}/etc/mysql")

# glibc and the loader are the host's: they must match the host kernel and
# loader, and OL10's are newer than the build host's.
set(host_libs
    "^ld-linux"
    "^libc\\.so"
    "^libm\\.so"
    "^libdl\\.so"
    "^libpthread\\.so"
    "^librt\\.so"
    "^libutil\\.so"
    "^libresolv\\.so"
    "^libanl\\.so"
    "^linux-vdso")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${EXE}"
    MODULES "${PLATFORM}"
    RESOLVED_DEPENDENCIES_VAR resolved
    UNRESOLVED_DEPENDENCIES_VAR unresolved
    PRE_EXCLUDE_REGEXES ${host_libs}
    POST_EXCLUDE_REGEXES ${host_libs})
if(unresolved)
    message(FATAL_ERROR "GmpSignBundle: unresolved libraries: ${unresolved}")
endif()
foreach(lib ${resolved})
    get_filename_component(name "${lib}" NAME)
    foreach(re ${host_libs})
        if(name MATCHES "${re}")
            set(name "")
            break()
        endif()
    endforeach()
    if(name STREQUAL "")
        continue()
    endif()
    # Copy the file itself under the name the binaries ask for.
    file(REAL_PATH "${lib}" real)
    configure_file("${real}" "${stage}/lib/${name}" COPYONLY)
endforeach()

# Fonts, and a fontconfig file that names only them, so rendering does not
# depend on what the host has installed.  The program points XDG_CACHE_HOME at
# a directory it removes on exit, which is where the cache goes.
if(NOT FONT_DIR)
    foreach(candidate /usr/share/fonts/dejavu /usr/share/fonts/dejavu-sans-fonts /usr/share/fonts/truetype/dejavu)
        if(IS_DIRECTORY "${candidate}")
            set(FONT_DIR "${candidate}")
            break()
        endif()
    endforeach()
endif()
file(GLOB_RECURSE fonts "${FONT_DIR}/*.ttf")
if(NOT fonts)
    message(FATAL_ERROR "GmpSignBundle: no TrueType fonts found (set FONT_DIR)")
endif()
file(COPY ${fonts} DESTINATION "${stage}/fonts")
file(WRITE "${stage}/fonts/fonts.conf"
    "<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"fonts.dtd\">\n<fontconfig>\n"
    "  <dir prefix=\"relative\">.</dir>\n"
    "  <cachedir prefix=\"xdg\">fontconfig</cachedir>\n"
    "</fontconfig>\n")

# Each binary finds lib/ relative to itself.
execute_process(COMMAND "${PATCHELF}" --set-rpath "$ORIGIN/../lib" "${stage}/bin/us_gmp_sign" COMMAND_ERROR_IS_FATAL ANY)
get_filename_component(platform_name "${PLATFORM}" NAME)
execute_process(COMMAND "${PATCHELF}" --set-rpath "$ORIGIN/../../lib" "${stage}/plugins/platforms/${platform_name}"
                COMMAND_ERROR_IS_FATAL ANY)
file(GLOB libs "${stage}/lib/*")
foreach(lib ${libs})
    execute_process(COMMAND "${PATCHELF}" --set-rpath "$ORIGIN" "${lib}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()

# The manifest the self-test checks.
file(GLOB_RECURSE files RELATIVE "${stage}" "${stage}/*")
list(SORT files)
set(manifest "")
foreach(f ${files})
    file(SHA256 "${stage}/${f}" digest)
    string(APPEND manifest "${digest}  ${f}\n")
endforeach()
file(WRITE "${stage}/manifest.sha256" "${manifest}")

set(tarball "${OUT_DIR}/us_gmp_sign-native-linux-x86_64-${VERSION}.tar.gz")
file(REMOVE "${tarball}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar czf "${tarball}" native
                WORKING_DIRECTORY "${OUT_DIR}" COMMAND_ERROR_IS_FATAL ANY)
file(SHA256 "${tarball}" tarball_digest)
get_filename_component(tarball_name "${tarball}" NAME)
file(WRITE "${tarball}.sha256" "${tarball_digest}  ${tarball_name}\n")
list(LENGTH files file_count)
message(STATUS "GmpSignBundle: ${tarball} (${file_count} files, sha256 ${tarball_digest})")
