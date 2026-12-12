# UltraScan3 GMP analysis library (us_gmp_analysis)
#
# The manual GMP fit-meniscus decision: its inputs, the fit, the desktop's
# rules and the commit.  The desktop fit-meniscus dialog and the headless
# us_gmp_fitmen link it, so both decide and commit the same way.  Utils and
# Qt Core only; no widgets.  Two static variants follow utils, as in
# gmp_signing.

file(GLOB GMP_ANALYSIS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB GMP_ANALYSIS_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")

function(us3_add_gmp_analysis target utils)
    add_library(${target} STATIC ${GMP_ANALYSIS_SOURCES} ${GMP_ANALYSIS_HEADERS})
    target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${target} PUBLIC ${utils} Qt::Core)
    set_target_properties(${target} PROPERTIES
            POSITION_INDEPENDENT_CODE ON
            AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
            )
endfunction()

us3_add_gmp_analysis(us_gmp_analysis UltraScan3::Utils)
add_library(UltraScan3::GmpAnalysis ALIAS us_gmp_analysis)

if(TARGET UltraScan3::Utils_Static)
    us3_add_gmp_analysis(us_gmp_analysis_static UltraScan3::Utils_Static)
    add_library(UltraScan3::GmpAnalysis_Static ALIAS us_gmp_analysis_static)
endif()
