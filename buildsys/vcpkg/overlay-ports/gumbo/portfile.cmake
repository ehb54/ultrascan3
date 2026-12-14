vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

# UltraScan3 overlay: identical to the upstream port at the vcpkg baseline in
# vcpkg.json except for this source fetch. Upstream downloads a Codeberg
# tag-archive tarball and pins its SHA512, but Codeberg (Forgejo) regenerates
# those archives on demand rather than serving a byte-stable file, so the
# pinned hash drifts and the download fails with "unexpected hash" (seen on
# 0.12.3 and 0.13.2; upstream re-pinned it in #53170). Fetching the tag's
# commit by git is immutable. REF is the commit of tag ${VERSION}.
vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL "https://codeberg.org/gumbo-parser/gumbo-parser.git"
    REF 33103d884bbc77807d188e1a04cf9a83f19f4c5f # 0.14.1
)

file(COPY "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" DESTINATION "${SOURCE_PATH}")

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DPACKAGE_VERSION=${VERSION} # For pkg file
)

vcpkg_cmake_install()

vcpkg_copy_pdbs()

vcpkg_cmake_config_fixup(PACKAGE_NAME unofficial-gumbo CONFIG_PATH share/unofficial-gumbo)

vcpkg_fixup_pkgconfig()

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
)

vcpkg_install_copyright(FILE_LIST
    "${SOURCE_PATH}/doc/COPYING"
    "${SOURCE_PATH}/src/utf8.c"
)
