# GMP acquisition baseline harness: the us_comproject libraries plus a QTest driver.

find_package(${QT_VERSION_BASE} REQUIRED COMPONENTS Test)

add_executable(us_gmp_baseline
        gmp_baseline.cpp
        modal_driver.cpp
        modal_driver.h
        capture.cpp
        capture.h
        )

set_target_properties(us_gmp_baseline PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        AUTOMOC_MOC_OPTIONS "--no-notes"
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )

target_include_directories(us_gmp_baseline PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        )

target_link_libraries(us_gmp_baseline PRIVATE
        us_program_common
        us_programs_comproject
        ${QT_VERSION_BASE}::DataVisualization
        ${QT_VERSION_BASE}::Test
        )

# Desktop import of a web-monitored run (from the stored Optima artifact)
add_executable(us_gmp_import_web
        gmp_import_web.cpp
        modal_driver.cpp
        modal_driver.h
        capture.cpp
        capture.h
        )

set_target_properties(us_gmp_import_web PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        AUTOMOC_MOC_OPTIONS "--no-notes"
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )

target_include_directories(us_gmp_import_web PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        )

target_link_libraries(us_gmp_import_web PRIVATE
        us_program_common
        us_programs_comproject
        ${QT_VERSION_BASE}::DataVisualization
        ${QT_VERSION_BASE}::Test
        )
