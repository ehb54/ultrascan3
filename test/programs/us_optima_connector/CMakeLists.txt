# The Optima connector's executors, observer, configuration and plugin gate over fakes, and
# US_LinkSsl's verified mode against openssl s_server.
if(TARGET us_optima_connector_core)
    include(GoogleTest)
    add_executable(test_us_optima_connector
            test_oc_classify.cpp
            test_oc_command_executor.cpp
            test_oc_config.cpp
            test_oc_feed_writer.cpp
            test_oc_observer.cpp
            test_oc_plugin_gate.cpp
            test_oc_submit_executor.cpp
            test_oc_worker.cpp)
    target_include_directories(test_us_optima_connector PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_us_optima_connector PRIVATE us_optima_connector_core gtest gtest_main)
    set_target_properties(test_us_optima_connector PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    gtest_discover_tests(test_us_optima_connector
            PROPERTIES LABELS "programs;optima-connector" TIMEOUT 60
            DISCOVERY_TIMEOUT 60)

    # LimsStore against a loaded instance database; skipped unless US3_TEST_OPTIMA_DB_* name one
    add_executable(test_us_optima_lims_store_db test_oc_lims_store_db.cpp)
    target_link_libraries(test_us_optima_lims_store_db PRIVATE us_optima_connector_adapters gtest)
    set_target_properties(test_us_optima_lims_store_db PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    gtest_discover_tests(test_us_optima_lims_store_db
            PROPERTIES LABELS "gtest-db-optima-connector" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)

    # The adapter's reading of the reviewed input, when US_OptimaSubmit is in the tree
    if(EXISTS "${CMAKE_SOURCE_DIR}/utils/us_optima_submit.h")
        add_executable(test_us_optima_submit_adapter test_oc_submit_adapter.cpp)
        target_link_libraries(test_us_optima_submit_adapter PRIVATE us_optima_connector_adapters gtest)
        set_target_properties(test_us_optima_submit_adapter PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
        gtest_discover_tests(test_us_optima_submit_adapter
                PROPERTIES LABELS "programs;optima-connector" TIMEOUT 120
                DISCOVERY_TIMEOUT 60)
    endif()

    add_executable(test_us_optima_link test_oc_link.cpp)
    target_link_libraries(test_us_optima_link PRIVATE UltraScan3::Utils Qt::Core Qt::Network gtest gtest_main)
    set_target_properties(test_us_optima_link PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    gtest_discover_tests(test_us_optima_link
            PROPERTIES LABELS "programs;optima-connector" TIMEOUT 120
            DISCOVERY_TIMEOUT 60)
else()
    message(STATUS "test: skipping the Optima connector tests (US3_BUILD_OPTIMA_CONNECTOR is OFF)")
endif()
