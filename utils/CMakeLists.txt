# UltraScan3 Utils Library
# Based on library.pri configuration

# Auto-discover source files
file(GLOB UTILS_SOURCES "*.cpp")
file(GLOB UTILS_HEADERS "*.h")

# Exclude instrument-specific DB importers when building without database support.
# US_CfaData (SQLite) and US_XpnData (PostgreSQL) are data-acquisition components
# that are not needed for the HPC compute-only profile.
# US_LinkSsl manages SSL connections to the Optima instrument — also GUI/DB only.
if(US3_NO_DB)
    list(REMOVE_ITEM UTILS_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/us_cfa_data.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/us_xpn_data.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/us_link_ssl.cpp"
    )
    list(REMOVE_ITEM UTILS_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/us_cfa_data.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/us_xpn_data.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/us_link_ssl.h"
    )
endif()

# The calculations (us_calc_*.cpp) are compiled without floating-point
# contraction (FMA), so their basic arithmetic does not depend on it (see
# us_calc_fp.h, whose pragmas also cover MSVC and qmake builds).
if(NOT MSVC)
    file(GLOB CALC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/us_calc_*.cpp")
    set_source_files_properties(${CALC_SOURCES} PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()

# Generate build-time debug_text defaults header for both shared and static utils.
set(US3_DEFAULT_DEBUG_TEXT_C_ESCAPED "${US3_DEFAULT_DEBUG_TEXT}")
string(REPLACE "\\" "\\\\" US3_DEFAULT_DEBUG_TEXT_C_ESCAPED "${US3_DEFAULT_DEBUG_TEXT_C_ESCAPED}")
string(REPLACE "\"" "\\\"" US3_DEFAULT_DEBUG_TEXT_C_ESCAPED "${US3_DEFAULT_DEBUG_TEXT_C_ESCAPED}")
string(REPLACE "\r" "" US3_DEFAULT_DEBUG_TEXT_C_ESCAPED "${US3_DEFAULT_DEBUG_TEXT_C_ESCAPED}")
string(REPLACE "\n" "," US3_DEFAULT_DEBUG_TEXT_C_ESCAPED "${US3_DEFAULT_DEBUG_TEXT_C_ESCAPED}")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/us_debug_text_defaults.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/us_debug_text_defaults.h"
    @ONLY
)
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/us_debug_text.cpp"
    PROPERTIES COMPILE_DEFINITIONS US3_HAS_DEBUG_TEXT_DEFAULTS_H
)

# Compile in the web addresses of the services the programs contact.
include(Endpoints)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/us_endpoints_config.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/us_endpoints_config.h"
    @ONLY
)
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/us_endpoints.cpp"
    PROPERTIES COMPILE_DEFINITIONS US3_HAS_ENDPOINTS_CONFIG_H
)

# Create the utils library
add_library(us_utils ${UTILS_SOURCES} ${UTILS_HEADERS})

if(APPLE)
    # Force all symbols to be exported at link time
    target_link_options(us_utils PRIVATE
            "LINKER:-export_dynamic"
            "LINKER:-all_load"
            )
    # Override any inherited visibility settings
    target_compile_options(us_utils PRIVATE -fvisibility=default)
elseif(UNIX)
    # Force all symbols to be exported at link time
    target_link_options(us_utils PRIVATE
            "LINKER:--export-dynamic"
    )
    # Override any inherited visibility settings
    target_compile_options(us_utils PRIVATE -fvisibility=default)
endif()

# Set library properties - MERGED with visibility settings
set_target_properties(us_utils PROPERTIES
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
        OUTPUT_NAME "us_utils${PROJECT_VERSION_MAJOR}"
        CXX_VISIBILITY_PRESET default
        C_VISIBILITY_PRESET default
        VISIBILITY_INLINES_HIDDEN OFF
        POSITION_INDEPENDENT_CODE ON
        )

# Platform-specific properties
if(APPLE)
    set_target_properties(us_utils PROPERTIES
            MACOSX_RPATH ON
            INSTALL_RPATH "@loader_path;@loader_path/../lib"
            )
elseif(UNIX)
    set_target_properties(us_utils PROPERTIES
            INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib"
            )
elseif(WIN32)
    # Windows handles DLLs differently
    set_target_properties(us_utils PROPERTIES
            WINDOWS_EXPORT_ALL_SYMBOLS OFF  # We'll use explicit exports
            )
    # Use BigObj format for large files
    if(MSVC)
        target_compile_options(us_utils PRIVATE "/bigobj")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(us_utils PRIVATE "-Wa,-mbig-obj")
    endif()
endif()

# Ensure dynamic Qt linking - ALL PLATFORMS
target_compile_definitions(us_utils
        PUBLIC
        QT_SHARED
        PRIVATE
        QT_PLUGIN
        )

## Symbol visibility flags for GCC/Clang (Linux, macOS)
#if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
#    target_compile_options(us_utils PRIVATE
#            -fvisibility=hidden
#            -fvisibility-inlines-hidden
#            )
#endif()

# Include directories
target_include_directories(us_utils
        PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}  # For generated headers
        )

# Core Qt libraries + OpenSSL (always needed — us_crypto.cpp uses EVP directly)
target_link_libraries(us_utils
        PUBLIC
        Qt::Core
        Qt::Xml
        Qt::Network
        OpenSSL::SSL
        OpenSSL::Crypto
        LibArchive::LibArchive
        )

# Database support (APP/TEST profiles only)
if(NOT US3_NO_DB)
    target_link_libraries(us_utils
            PUBLIC
            Qt::Sql
            MySQL::Client
            )
endif()

# Platform-specific libraries
if(UNIX AND NOT APPLE)
    # Linux-specific libraries
    if(X11_FOUND)
        target_link_libraries(us_utils PUBLIC ${X11_LIBRARIES})
        target_include_directories(us_utils PUBLIC ${X11_INCLUDE_DIR})
    endif()
elseif(WIN32)
    # Windows system libraries
    target_link_libraries(us_utils PUBLIC ${WIN32_SYSTEM_LIBS})
    target_compile_definitions(us_utils PRIVATE US_MAKE_DLL US_MAKE_UTIL_DLL)
endif()

# Compiler-specific options for debugging
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    if(MSVC)
        target_compile_options(us_utils PRIVATE /Zi /Od)
    else()
        target_compile_options(us_utils PRIVATE -g -O0)
    endif()
endif()

# Export this target for use by other parts of the project
add_library(UltraScan3::Utils ALIAS us_utils)

# =============================================================================
# OPTIONAL: Build static library for unit testing
# =============================================================================
if(BUILD_TESTING OR US3_PREFER_STATIC)
    message(STATUS "Building static utils library for testing")

    # Create STATIC library specifically for testing
    add_library(us_utils_static STATIC ${UTILS_SOURCES} ${UTILS_HEADERS})

    # Set properties for STATIC library
    set_target_properties(us_utils_static PROPERTIES
            OUTPUT_NAME "us_utils${PROJECT_VERSION_MAJOR}_static"
            POSITION_INDEPENDENT_CODE ON
            )

    # Apply same compile definitions
    target_compile_definitions(us_utils_static
            PUBLIC
            QT_SHARED
            US_UTIL_STATIC
            )

    # Apply same include directories
    target_include_directories(us_utils_static
            PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_BINARY_DIR}
            )

    # Core Qt libraries + OpenSSL (always needed)
    target_link_libraries(us_utils_static
            PUBLIC
            Qt::Core
            Qt::Xml
            Qt::Network
            OpenSSL::SSL
            OpenSSL::Crypto
            LibArchive::LibArchive
            )

    # Database support (APP/TEST profiles only)
    if(NOT US3_NO_DB)
        target_link_libraries(us_utils_static
                PUBLIC
                Qt::Sql
                MySQL::Client
                )
    endif()

    # Platform-specific libraries
    if(UNIX AND NOT APPLE)
        if(X11_FOUND)
            target_link_libraries(us_utils_static PUBLIC ${X11_LIBRARIES})
            target_include_directories(us_utils_static PUBLIC ${X11_INCLUDE_DIR})
        endif()
    elseif(WIN32)
        target_link_libraries(us_utils_static PUBLIC ${WIN32_SYSTEM_LIBS})
        # Use BigObj format for large files
        if(MSVC)
            target_compile_options(us_utils_static PRIVATE "/bigobj")
        elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(us_utils_static PRIVATE "-Wa,-mbig-obj")
        endif()
    endif()

    # Debug options
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        if(MSVC)
            target_compile_options(us_utils_static PRIVATE /Zi /Od)
        else()
            target_compile_options(us_utils_static PRIVATE -g -O0)
        endif()
    endif()

    # Export static library alias
    add_library(UltraScan3::Utils_Static ALIAS us_utils_static)

else()
    message(STATUS "Skipping static utils library (testing disabled)")
endif()
# END: Build static library for unit testing

# Installation - only install the shared library
install(TARGETS us_utils
        EXPORT UltraScan3Targets
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin
        )

# Registration trust roots are build inputs. Never read them from user settings.
set(US3_REGISTRATION_KEYS "" CACHE STRING "Semicolon-separated key-id:base64-public-key pairs")
set(US3_REGISTRATION_ENTRIES "")
foreach(entry IN LISTS US3_REGISTRATION_KEYS)
    if(NOT entry MATCHES "^([A-Za-z0-9_-]+):([A-Za-z0-9+/]+=)$")
        message(FATAL_ERROR "Invalid registration public key entry")
    endif()
    string(LENGTH "${CMAKE_MATCH_2}" key_length)
    if(NOT key_length EQUAL 44)
        message(FATAL_ERROR "Ed25519 public keys require 32 bytes")
    endif()
    string(APPEND US3_REGISTRATION_ENTRIES "{\"${CMAKE_MATCH_1}\", QByteArray::fromBase64(\"${CMAKE_MATCH_2}\")},\n")
endforeach()
configure_file(us_registration_keys.h.in us_registration_keys.h @ONLY)
