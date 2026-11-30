# Auto-generated CMakeLists.txt for us_reassign_reviewers_gmp

set(src_dir ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(us_reassign_reviewers_gmp
        ${src_dir}/us_reassign_reviewers_gmp_main.cpp
        ${src_dir}/../us_esigner_gmp/us_esigner_gmp.cpp
)

target_link_libraries(us_reassign_reviewers_gmp
    PRIVATE
        us_program_common
        UltraScan3::GmpSigning  # us_esigner_gmp.cpp signs through it
)

target_include_directories(us_reassign_reviewers_gmp
    PRIVATE
        ${src_dir}
        ${src_dir}../us_esigner_gmp/
)
