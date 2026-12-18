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

# Desktop completion of a GMP run whose analysis has finished: the move to REPORT and the published report
add_executable(us_gmp_complete_web
        gmp_complete_web.cpp
        modal_driver.cpp
        modal_driver.h
        capture.cpp
        capture.h
        )

set_target_properties(us_gmp_complete_web PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        AUTOMOC_MOC_OPTIONS "--no-notes"
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )

target_include_directories(us_gmp_complete_web PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        )

target_link_libraries(us_gmp_complete_web PRIVATE
        us_program_common
        us_programs_comproject
        ${QT_VERSION_BASE}::DataVisualization
        ${QT_VERSION_BASE}::Test
        )

# One desktop e-signature on a published GMP report
add_executable(us_gmp_esign_web
        gmp_esign_web.cpp
        modal_driver.cpp
        modal_driver.h
        capture.cpp
        capture.h
        )

set_target_properties(us_gmp_esign_web PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        AUTOMOC_MOC_OPTIONS "--no-notes"
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )

target_include_directories(us_gmp_esign_web PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        )

target_link_libraries(us_gmp_esign_web PRIVATE
        us_program_common
        us_programs_gmp
        ${QT_VERSION_BASE}::Test
        )

# Desktop protocol development, driven from a finished run or opening a development record
add_executable(us_protocol_dev_drive
        protocol_dev_drive.cpp
        modal_driver.cpp
        modal_driver.h
        sandbox.h
        ${CMAKE_SOURCE_DIR}/programs/us_protocol_dev/us_protocol_dev_gui.cpp
        ${CMAKE_SOURCE_DIR}/programs/us_protocol_dev/us_protocol_dev_gui.h
        )

set_target_properties(us_protocol_dev_drive PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        AUTOMOC_MOC_OPTIONS "--no-notes"
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )

target_include_directories(us_protocol_dev_drive PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/programs/us_protocol_dev
        )

target_link_libraries(us_protocol_dev_drive PRIVATE
        us_program_common
        us_programs_gmp
        ${QT_VERSION_BASE}::DataVisualization
        ${QT_VERSION_BASE}::Test
        )
