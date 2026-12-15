# Configures only the GMP signing library's qpdf check, for gmp_signing_qpdf_* tests.
cmake_minimum_required(VERSION 3.21)
project(gmp_signing_qpdf_configure NONE)
list(APPEND CMAKE_MODULE_PATH "${US3_SOURCE_DIR}/admin/cmake")
include(Us3GmpQpdf)
us3_find_gmp_qpdf()
