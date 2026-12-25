# =============================================================================
# at-spi2-core — no-op overlay port for UltraScan3
# =============================================================================
# The upstream at-spi2-core port requires libXtst (the X11 XTEST extension)
# from the system package manager. On Rocky/RHEL 8 this header is in
# libXtst-devel which is not available in BaseOS/AppStream/EPEL without
# additional repo configuration, and vcpkg hard-errors when meson cannot
# find xtst via pkg-config.
#
# This port satisfies vcpkg's dependency graph without building AT-SPI2
# from source. The OL10 desktop toolchain builds Qt's accessibility bridge
# against the distribution's at-spi2-core-devel package.
# =============================================================================

set(VCPKG_BUILD_TYPE release)  # no debug artifacts either

# Nothing to download, configure, build, or install.
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
