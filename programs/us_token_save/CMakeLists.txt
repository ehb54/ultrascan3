# Headless one-shot save with a session token; links only usutils.
add_executable(us_token_save ${CMAKE_CURRENT_SOURCE_DIR}/us_token_save.cpp)
target_link_libraries(us_token_save PRIVATE UltraScan3::Utils)
