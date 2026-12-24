# Web services the desktop programs contact. A preview build overrides these
# with -D. They are compiled in and cannot be changed while a program runs.
# Links to public pages are not settings; see utils/us_endpoints.cpp.
#
# utils/us_endpoints.cpp repeats these defaults for qmake builds.
set(US3_REGISTRATION_ORIGIN "https://ultrascan.aucsolutions.com" CACHE STRING
    "HTTPS origin of the registration website, without a path or final slash")
set(US3_REGISTRATION_ISSUER "https://ultrascan.aucsolutions.com" CACHE STRING
    "Issuer that a signed registration must name")
set(US3_NOTICES_URL "https://ultrascan.aucsolutions.com/notices.json" CACHE STRING
    "HTTPS address of the notices feed")

# The values go into C++ strings, so accept only plain addresses.
set(_us3_origin "https://[a-z0-9]([a-z0-9.-]*[a-z0-9])?(:[0-9]+)?")
foreach(_us3_setting US3_REGISTRATION_ORIGIN US3_REGISTRATION_ISSUER)
    if(NOT "${${_us3_setting}}" MATCHES "^${_us3_origin}$")
        message(FATAL_ERROR
            "${_us3_setting} must be a lowercase HTTPS origin such as https://localhost:18443, not '${${_us3_setting}}'")
    endif()
endforeach()
if(NOT "${US3_NOTICES_URL}" MATCHES "^${_us3_origin}/[A-Za-z0-9._~/-]*$")
    message(FATAL_ERROR
        "US3_NOTICES_URL must be an HTTPS address with a path, not '${US3_NOTICES_URL}'")
endif()

# The website signs registrations with its own origin as the issuer. Require
# both settings, so that changing the address never changes the trusted issuer
# unnoticed.
if(NOT "${US3_REGISTRATION_ORIGIN}" STREQUAL "${US3_REGISTRATION_ISSUER}")
    message(FATAL_ERROR
        "US3_REGISTRATION_ORIGIN (${US3_REGISTRATION_ORIGIN}) and "
        "US3_REGISTRATION_ISSUER (${US3_REGISTRATION_ISSUER}) must be the same")
endif()

message(STATUS "Registration website and issuer: ${US3_REGISTRATION_ORIGIN}")
message(STATUS "Notices feed: ${US3_NOTICES_URL}")
