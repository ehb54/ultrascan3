# CMakeLists.txt for us_search_runs

set(src_dir ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(us_search_runs
    ${src_dir}/us_search_runs_main.cpp
    ${src_dir}/us_search_runs.cpp
)

target_link_libraries(us_search_runs
    PRIVATE
        us_program_common
)

target_include_directories(us_search_runs
    PRIVATE
        ${src_dir}
)
