# us_optima_connector: the supervised headless service between the LIMS Optima plugin and the
# instruments. Off by default; enable with -DUS3_BUILD_OPTIMA_CONNECTOR=ON.

option(US3_BUILD_OPTIMA_CONNECTOR "Build the headless Optima connector service" OFF)
if(NOT US3_BUILD_OPTIMA_CONNECTOR)
    return()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Network Sql)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

# Executors, observer and configuration: Qt Core only, so the unit tests need no database or display
add_library(us_optima_connector_core STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_types.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_config.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_health.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_classify.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_observer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_command_executor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_submit_executor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_worker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_feed_writer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_plugin_gate.cpp
)
target_include_directories(us_optima_connector_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(us_optima_connector_core PUBLIC Qt::Core OpenSSL::Crypto)
set_target_properties(us_optima_connector_core PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

# Adapters over US_LinkSsl, US_XpnData, US_DB2 and the extracted US_OptimaSubmit
add_library(us_optima_connector_adapters STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_adapters_native.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_lims_store.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_submit_adapter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/oc_service.cpp
)
target_link_libraries(us_optima_connector_adapters
    PUBLIC
        us_optima_connector_core
        UltraScan3::Utils
        Qt::Core
        Qt::Network
        Qt::Sql
)
if(EXISTS "${CMAKE_SOURCE_DIR}/utils/us_optima_submit.h")
    target_compile_definitions(us_optima_connector_adapters PRIVATE US_OPTIMA_HAVE_SUBMIT)
else()
    message(STATUS "us_optima_connector: utils/us_optima_submit.h is absent; submissions are refused")
endif()
set_target_properties(us_optima_connector_adapters PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

add_executable(us_optima_connector ${CMAKE_CURRENT_SOURCE_DIR}/us_optima_connector.cpp)
target_link_libraries(us_optima_connector PRIVATE us_optima_connector_adapters)
# Installed beside its libraries (/opt/ultrascan3/{bin,lib}); never search the build tree once installed.
# Run from the build tree with LD_LIBRARY_PATH naming the Qt libraries.
set_target_properties(us_optima_connector PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
    BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/../lib" INSTALL_RPATH_USE_LINK_PATH OFF)
