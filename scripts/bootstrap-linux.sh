#!/usr/bin/env bash
# =============================================================================
# bootstrap-linux.sh -- UltraScan3 Linux OS-level prerequisite installer
#
# PURPOSE
# -------
# Installs the system packages and tools that must exist on a machine BEFORE
# build.sh is run.  This script does NOT build UltraScan3, does NOT invoke
# vcpkg, and does NOT duplicate any logic that belongs in build.sh.
#
# vcpkg builds almost everything from source, but it still requires a set of
# system-level tools (compilers, autotools, ninja, pkg-config, GL/X11 headers,
# etc.) that are not part of the compiler toolchain itself.  This is exactly
# what bootstrap-linux.sh installs.
#
# USAGE
# -----
#   ./scripts/bootstrap-linux.sh [OPTIONS]
#
# OPTIONS
#   --hpc      Also install MPI (required for the HPC build profile)
#   --pkg      Enable Linux packaging prerequisite handling for --pkg builds
#   --dry-run  Print the packages and privileged commands without running them
#   --help     Show this message and exit
#
# SUPPORTED PLATFORMS
# -------------------
#   Ubuntu 22.04 LTS (Jammy)
#   Ubuntu 24.04 LTS (Noble)  <-- primary GitHub Actions runner target
#   Debian 12 (Bookworm)
#   Rocky Linux 8, 10
#   AlmaLinux 8, 10
#   Oracle Linux 8, 10
#   RHEL 8, 10
#
# macOS is intentionally out of scope: Homebrew and Xcode are developer
# choices that build.sh already handles (Xcode version switching, MPI hint).
#
# DESIGN PRINCIPLES
# -----------------
#   - Idempotent: safe to run on a machine where packages are already present
#   - Non-interactive by default in CI (CI=true), prompts locally
#   - Uses sudo only when not already root
#   - Exits clearly with a message when the platform is unsupported
# =============================================================================

set -euo pipefail

# =============================================================================
# ARGUMENT PARSING
# =============================================================================
INSTALL_HPC=false
INSTALL_PKG=false
DRY_RUN=false

for arg in "$@"; do
  case "$arg" in
    --hpc)      INSTALL_HPC=true  ;;
    --pkg)      INSTALL_PKG=true  ;;
    --dry-run)  DRY_RUN=true      ;;
    --help)
      sed -n '/^# USAGE/,/^# ====/p' "$0" | grep -v '^# ====' | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *)
      echo "ERROR: Unknown option: $arg"
      echo "Run '$0 --help' for usage information."
      exit 1
      ;;
  esac
done

# =============================================================================
# HELPERS
# =============================================================================
log()  { echo "[bootstrap] $*"; }
warn() { echo "[bootstrap] WARNING: $*" >&2; }
die()  { echo "[bootstrap] ERROR: $*" >&2; exit 1; }

# Use sudo only when not already root (CI Docker containers run as root)
SUDO=""
if [ "$(id -u)" != "0" ]; then
  SUDO="sudo"
fi

# Every change to the system goes through run_privileged or write_system_file.
# With --dry-run they print the change instead of making it, so the preview
# follows the same decisions as the installation.
run_privileged() {
  if [ "$DRY_RUN" = true ]; then
    log "  ${DEBIAN_FRONTEND:+DEBIAN_FRONTEND=$DEBIAN_FRONTEND }${SUDO:+$SUDO }$*"
  else
    ${SUDO:+$SUDO} "$@"
  fi
}

# write_system_file PATH: write stdin to PATH.
write_system_file() {
  if [ "$DRY_RUN" = true ]; then
    log "  write $1 with this content:"
    sed 's/^/      /'
  else
    ${SUDO:+$SUDO} bash -c "cat > $1"
  fi
}

# Detect CI mode or NONINTERACTIVE
NON_INTERACTIVE=false
if [ "${CI:-false}" = "true" ] || [ "${US3_BOOTSTRAP_NONINTERACTIVE:-false}" = "true" ]; then
  NON_INTERACTIVE=true
fi

# =============================================================================
# PLATFORM DETECTION
# =============================================================================
log "Detecting platform..."

OS_ID=""
OS_VERSION_ID=""
OS_CODENAME=""

if [ -f /etc/os-release ]; then
  # shellcheck disable=SC1091
  . /etc/os-release
  OS_ID="${ID:-}"
  OS_VERSION_ID="${VERSION_ID:-}"
  OS_CODENAME="${VERSION_CODENAME:-}"
fi

# Determine distro family — all subsequent logic branches on DISTRO_FAMILY,
# not on OS_ID directly, so adding a new distro only requires updating here.
DISTRO_FAMILY=""
case "$OS_ID" in
  ubuntu|debian)
    DISTRO_FAMILY="debian"
    ;;
  rhel|centos|rocky|almalinux|ol)
    DISTRO_FAMILY="rhel"
    ;;
  "")
    die "Cannot determine OS. /etc/os-release not found or ID is missing."
    ;;
  *)
    die "Unsupported OS: '$OS_ID'. This script supports Ubuntu, Debian, Rocky Linux, AlmaLinux, and RHEL.
On macOS, build.sh handles Xcode selection and brew-based MPI hints directly."
    ;;
esac

# Major release (8, 10, ...) for RHEL-family repo and package names.
OS_MAJOR="${OS_VERSION_ID%%.*}"

# EPEL release package. Rocky and AlmaLinux ship it as epel-release; Oracle
# Linux names it per major release; RHEL has none and uses Fedora's
# RPM, which install_fedora_epel verifies first.
case "$OS_ID" in
  ol)   EPEL_PKG="oracle-epel-release-el${OS_MAJOR}" ;;
  rhel) EPEL_PKG="epel-release-latest-${OS_MAJOR}.noarch.rpm" ;;
  *)    EPEL_PKG="epel-release" ;;
esac

log "Detected: ${OS_ID} ${OS_VERSION_ID} (${OS_CODENAME:-n/a}) [family: ${DISTRO_FAMILY}]"
log ""

# install_fedora_epel: download Fedora's epel-release RPM, check that it is
# signed with the EPEL key for this release, and install it. dnf itself does not
# check the signature of an RPM that does not come from a repository.
# The key files are pinned by SHA-256. Their fingerprints are listed at
# https://fedoraproject.org/security/:
#   8:  94E279EB8D8F25B21810ADF121EA45AB2F86D6A1
#   9:  FF8AD1344597106ECE813B918A3872BF3228467C
#   10: 7D8D15CBFC4E62688591FB2633D98517E37ED158
install_fedora_epel() {
  local url="https://dl.fedoraproject.org/pub/epel" key="RPM-GPG-KEY-EPEL-${OS_MAJOR}" key_sha256 dir result
  case "$OS_MAJOR" in
    8)  key_sha256="cd1db21a863185127f2e3b264c97fb1c6c44c316385707999041ea475c110d1c" ;;
    9)  key_sha256="fcf0eab4f05a1c0de6363ac4b707600a27a9d774e9b491059e59e6921b255a84" ;;
    10) key_sha256="de390fc168eae5ab2852e9e93d34a0b9ddf05cf9ce90ee28d97de26a4b1f6b93" ;;
    *)  die "No EPEL signing key is known for RHEL '${OS_MAJOR}'." ;;
  esac

  if rpm -q epel-release &>/dev/null; then
    log "epel-release is already installed."
    return 0
  fi

  if [ "$DRY_RUN" = true ]; then
    log "  download ${url}/${EPEL_PKG} to a temporary directory"
    log "  verify its signature with ${url}/${key} (sha256 ${key_sha256}); stop if it does not match"
    run_privileged dnf install -y "<temporary directory>/${EPEL_PKG}"
    return 0
  fi

  dir="$(mktemp -d)"
  # shellcheck disable=SC2064
  trap "rm -rf '$dir'" EXIT
  curl -fsSL --proto-redir '=https' --retry 3 -o "$dir/$key" "$url/$key" \
    || die "Could not download the EPEL signing key: $url/$key"
  curl -fsSL --proto-redir '=https' --retry 3 -o "$dir/$EPEL_PKG" "$url/$EPEL_PKG" \
    || die "Could not download $url/$EPEL_PKG"
  echo "$key_sha256  $dir/$key" | sha256sum --check --status \
    || die "The EPEL signing key $url/$key is not the expected one. Nothing was installed."
  # A keyring of its own, so that only this key is accepted and the system
  # keyring stays as it is.
  rpmkeys --dbpath "$dir/keyring" --import "$dir/$key" \
    || die "Could not import the EPEL signing key."
  # An unsigned RPM also passes --checksig, so require a signature in the output.
  result="$(LC_ALL=C rpmkeys --dbpath "$dir/keyring" --checksig "$dir/$EPEL_PKG" 2>&1)" \
    && [[ "$result" == *": digests signatures OK" ]] \
    || die "$EPEL_PKG is not signed with the EPEL key. Nothing was installed. ($result)"
  log "Verified the signature of $EPEL_PKG."
  run_privileged dnf install -y "$dir/$EPEL_PKG"
  rm -rf "$dir"
  trap - EXIT
}

# CRB (CodeReady Builder) repository names, in the order they are tried:
#   Rocky 8.6 and later, AlmaLinux 10:  crb
#   Oracle Linux 8 / 10:                ol<major>_codeready_builder
#   RHEL 8 / 10:                        codeready-builder-for-rhel-<major>-<arch>-rpms
#   Rocky 8.5 and earlier:              powertools
CRB_REPOS=(
  crb
  "ol${OS_MAJOR}_codeready_builder"
  "codeready-builder-for-rhel-${OS_MAJOR}-$(uname -m)-rpms"
  powertools
)

# True when python3 is older than the 3.10 that vcpkg's meson port needs. If
# python3 is not installed yet, judge by the version the release ships: 3.6 on
# 8, 3.9 on 9, 3.12 on 10.
python3_too_old() {
  if command -v python3 &>/dev/null; then
    ! python3 -c 'import sys; sys.exit(0 if sys.version_info[:2] >= (3, 10) else 1)' 2>/dev/null
  else
    [ "${OS_MAJOR:-0}" -lt 10 ] 2>/dev/null
  fi
}

# =============================================================================
# PRECHECK: BASE TOOLS ALREADY ON PATH
# Diagnostic only. Missing tools will be installed below.
# =============================================================================
REQUIRED_TOOLS=(cmake git g++)
MISSING_TOOLS=()

for tool in "${REQUIRED_TOOLS[@]}"; do
  if ! command -v "$tool" &>/dev/null; then
    MISSING_TOOLS+=("$tool")
  fi
done

if [ ${#MISSING_TOOLS[@]} -eq 0 ]; then
  log "Base Linux build tools already present on PATH."
else
  log "Base Linux build tools missing from PATH: ${MISSING_TOOLS[*]}"
  log "bootstrap will install the required packages below."
fi
log ""

# =============================================================================
# PACKAGE LISTS
# =============================================================================
# Each group is documented with WHY it is needed, not just what it is.
# Packages are defined per distro family so the comments stay close to the
# code.  The logical groups (TOOLCHAIN, AUTOTOOLS, etc.) are identical across
# families — only the package names differ.
#
# RHEL-family notes:
#   - ninja-build, patchelf, nasm, autoconf-archive are in EPEL (enabled below).
#   - On Oracle Linux, EPEL is enabled via oracle-epel-release-el<major>.
#   - On Oracle Linux, CRB is named ol<major>_codeready_builder.
#   - RHEL has no epel-release package; Fedora's is downloaded and verified.
#   - On RHEL, CRB is named codeready-builder-for-rhel-<major>-<arch>-rpms.
#   - Many -devel packages live in the CRB/PowerTools repo (enabled below).
#   - The RHEL xcb packages are split differently from Debian but cover the
#     same XCB headers that vcpkg qtbase requires.
#   - openmpi-devel provides both the headers and the mpicxx wrapper binary.
#   - MPI module load is NOT required here because we install from dnf and
#     the wrappers land directly in /usr/bin.

if [ "$DISTRO_FAMILY" = "debian" ]; then

  # --- Core build toolchain -------------------------------------------------
  # cmake: project build system (requires >= 3.21; Ubuntu 24.04 ships 3.28)
  # ninja-build: the generator used by every CMake preset (see CMakePresets.json)
  # build-essential: gcc, g++, make, libc-dev — the baseline compiler suite
  # g++: explicit because vcpkg checks for it specifically on Linux
  # git: vcpkg clones itself and its ports from GitHub
  # pkg-config: used by vcpkg during port configure steps and by the CMake presets
  #             (PKG_CONFIG_PATH is set in the linux-base preset)
  PKGS_TOOLCHAIN=(
    cmake
    ninja-build
    build-essential
    g++
    git
    pkg-config
  )

  # --- Autotools chain ------------------------------------------------------
  # vcpkg builds several ports via ./configure (ICU, libmariadb internals, etc.).
  # Without the full autotools suite those configure scripts fail to run.
  # autoconf-archive: provides m4 macros used by some port configure.ac files
  # libtool: required by ports that build shared libraries via libtoolize
  # libltdl-dev: provides ltdl.h and m4/ltdl.m4 — a SEPARATE package from libtool.
  #              Required by ports whose configure.ac calls LT_LIB_DLLOAD or
  #              LT_INIT with dlopen support (e.g. libxcrypt): autoreconf -vfi
  #              fails with "possibly undefined macro: LT_LIB_DLLOAD" if this
  #              package is absent even when libtool itself is installed.
  PKGS_AUTOTOOLS=(
    autoconf
    autoconf-archive
    automake
    libtool
    libltdl-dev
  )

  # --- Archive and download utilities ---------------------------------------
  # curl: vcpkg uses curl to download port source archives
  # zip / unzip: vcpkg decompresses source archives during port builds
  # tar: used by vcpkg and by build.sh --pkg (Linux tarball packaging)
  PKGS_ARCHIVE=(
    curl
    zip
    unzip
    tar
  )

  # --- Binary patching ------------------------------------------------------
  # patchelf: vcpkg adjusts RPATH of installed .so files on Linux so that
  #           libraries are relocatable (sets $ORIGIN-relative RPATHs).
  #           Without it the "Adjusted RPATH of ..." steps in vcpkg output fail.
  PKGS_PATCHELF=(
    patchelf
  )

  # --- Assembly and code generation -----------------------------------------
  # nasm: vcpkg Qt and several image format ports (libjpeg-turbo, openssl)
  #       require NASM for optimised assembly routines
  # gperf: required by the Qt5/Qt6 qtbase vcpkg port for keyword hash tables
  # bison: required by libmariadb connector port (SQL parser grammar)
  # flex: required by libmariadb connector port (SQL lexer)
  # perl: provides Time::Piece (used by the OpenSSL Configure script invoked
  #   during vcpkg's openssl port build). Time::Piece lives in perl-modules-X.YY,
  #   pulled in by the "perl" metapackage -- NOT by "perl-base", which is all
  #   that's guaranteed present on minimal/CI images. There is no standalone
  #   "libtime-piece-perl" package on Ubuntu/Debian (verified: no such package
  #   exists in any Ubuntu or Debian suite) -- depend on "perl" instead, since
  #   its name and Time::Piece bundling are stable across releases, unlike the
  #   versioned perl-modules-X.YY package.
  PKGS_CODEGEN=(
    nasm
    gperf
    bison
    flex
    perl
  )

  # --- Python (Sphinx documentation) ----------------------------------------
  # python3 / pip: Sphinx is installed via pip from doc/manual/source/requirements.txt
  #                (build.sh handles the actual pip install; we just ensure python3
  #                and pip are available as prerequisites)
  PKGS_PYTHON=(
    python3
    python3-pip
  )

  # --- OpenGL / graphics headers --------------------------------------------
  # vcpkg Qt requires OpenGL and GLU headers at configure time even when
  # the final binary uses software rendering (e.g. offscreen in CI).
  # libgl-dev: provides GL/gl.h (Mesa implementation header)
  # libglu1-mesa-dev: provides GL/glu.h
  PKGS_OPENGL=(
    libgl-dev
    libglu1-mesa-dev
  )

  # --- X11 / display system headers -----------------------------------------
  PKGS_X11=(
    libx11-dev
    libx11-xcb-dev
    libxext-dev
    libxrender-dev
    libxi-dev
    libxrandr-dev
    libxcursor-dev
    libxinerama-dev
    libxkbcommon-dev
    libxkbcommon-x11-dev
    libsm-dev
    libice-dev
  )

  # --- XCB development headers ----------------------------------------------
  # vcpkg qtbase on Ubuntu requires the XCB development family from the system
  # package manager. The vcpkg port itself recommends:
  #   '^libxcb.*-dev' libx11-xcb-dev ...
  #
  # We install the core XCB family explicitly so local Ubuntu and GitHub Ubuntu
  # runners behave the same.
  PKGS_XCB=(
    libxcb1-dev
    libxcb-cursor-dev
    libxcb-glx0-dev
    libxcb-icccm4-dev
    libxcb-image0-dev
    libxcb-keysyms1-dev
    libxcb-randr0-dev
    libxcb-render-util0-dev
    libxcb-shape0-dev
    libxcb-shm0-dev
    libxcb-sync-dev
    libxcb-util-dev
    libxcb-xfixes0-dev
    libxcb-xinerama0-dev
    libxcb-xinput-dev
    libxcb-xkb-dev
  )

  # --- Font and graphics library headers ------------------------------------
  # libfontconfig1-dev: font configuration — required by Qt text rendering
  # libfreetype-dev: font rasterizer — required by Qt and several Qt modules
  # libharfbuzz-dev: text shaping — pulled in by Qt font stack
  PKGS_FONTS=(
    libfontconfig1-dev
    libfreetype-dev
    libharfbuzz-dev
  )

  # --- D-Bus ----------------------------------------------------------------
  # libdbus-1-dev: inter-process communication — required by Qt D-Bus module
  #               and the Qt xcb platform plugin
  PKGS_DBUS=(
    libdbus-1-dev
  )

  # --- EGL / Wayland (for Qt Wayland/EGL backend) ---------------------------
  # libegl-dev: EGL headers — required by Qt EGL and EGLFS plugins
  # libwayland-dev: Wayland protocol — required by Qt Wayland platform plugin
  # wayland-protocols: extra Wayland protocol definitions used during Qt build
  PKGS_EGL=(
    libegl1-mesa-dev
    libwayland-dev
    wayland-protocols
  )

  # --- Input / multimedia device headers ------------------------------------
  # libinput-dev: input device abstraction — required by Qt libinput plugin
  # libudev-dev: udev device enumeration — required by Qt udev plugin
  # libasound2-dev: ALSA audio — required by Qt Multimedia on Linux
  # libpulse-dev: PulseAudio — required by Qt Multimedia on Linux
  PKGS_INPUT=(
    libinput-dev
    libudev-dev
    libasound2-dev
    libpulse-dev
  )

  # --- MPI (optional, --hpc flag) -------------------------------------------
  # Required only for the HPC build profile (mpicxx must be on PATH).
  # Using openmpi as the default; mpich is an acceptable substitute.
  # libgomp1: OpenMPI's runtime (libmpi.so) links against libgomp for its
  #   atomics/threading fallback. Not pulled in by build-essential on minimal
  #   images (Docker/WSL bare Ubuntu), so it must be listed explicitly or
  #   us_mpi_analysis fails to link/run with "libgomp.so.1: cannot open
  #   shared object file".
  PKGS_HPC=(
    libopenmpi-dev
    openmpi-bin
    libgomp1
  )

elif [ "$DISTRO_FAMILY" = "rhel" ]; then

  # --- Core build toolchain -------------------------------------------------
  # gcc-c++: the g++ equivalent on RHEL/Rocky — vcpkg checks for c++ compiler
  # gcc-toolset-13: provides GCC 13 on Rocky/RHEL 8 via SCL.
  #   Rocky 8's default GCC 8.5 cannot build Qt 6.12: since Qt 6.10 its C++17
  #   noexcept correctness checks fail (static_assert in qcomparehelpers.h).
  #   GCC 13 matches the compiler used on Ubuntu 24.04 and builds Qt 6.12 cleanly.
  #   Activation: build-toolchain.sh and build.sh source the toolset environment
  #   before invoking vcpkg.
  # ninja-build: from EPEL — the generator used by every CMake preset
  # cmake: RHEL 8 BaseOS ships cmake 3.26+ which satisfies our >= 3.21 requirement
  # git: vcpkg clones itself and its ports from GitHub
  # pkgconf-pkg-config: provides pkg-config on RHEL 8 (pkg-config is an alias)
  # make: required by some vcpkg port build systems that fall back from ninja
  #   RHEL 10 ships GCC 14 as the system compiler and has no gcc-toolset-13,
  #   so the toolset is only requested on older releases.
  PKGS_TOOLCHAIN=(
    cmake
    ninja-build
    gcc
    gcc-c++
    make
    git
    pkgconf-pkg-config
  )
  if [ "${OS_MAJOR:-0}" -lt 10 ] 2>/dev/null; then
    PKGS_TOOLCHAIN+=(gcc-toolset-13)
  fi

  # --- Autotools chain ------------------------------------------------------
  # Same logical role as on Debian. autoconf-archive is in EPEL on Rocky/RHEL
  # and also in Oracle Linux EPEL (oracle-epel-release-el<major>); it is
  # available on all supported variants once EPEL is enabled.
  # libtool-ltdl-devel: the RHEL equivalent of Debian's libltdl-dev —
  #   provides ltdl.h required by ports that call LT_LIB_DLLOAD in configure.ac
  PKGS_AUTOTOOLS=(
    autoconf
    autoconf-archive
    automake
    libtool
    libtool-ltdl-devel
  )

  # --- Archive and download utilities ---------------------------------------
  # Same role as on Debian. All available in BaseOS/AppStream.
  PKGS_ARCHIVE=(
    curl
    zip
    unzip
    tar
  )

  # --- Binary patching ------------------------------------------------------
  # patchelf: from EPEL — same role as on Debian (vcpkg RPATH adjustment)
  PKGS_PATCHELF=(
    patchelf
  )

  # --- Assembly and code generation -----------------------------------------
  # nasm: from EPEL on Rocky 8 — same role as on Debian
  # gperf: in AppStream — same role as on Debian
  # bison: in AppStream — same role as on Debian
  # flex: in AppStream — same role as on Debian
  # file: provides /usr/bin/file — used by autoconf-generated configure scripts
  #   to detect file types; absent from the minimal Rocky 8 container image
  #   and causes configure to fail with "No such file or directory".
  # perl-IPC-Cmd: required by vcpkg's openssl portfile (unix/portfile.cmake uses
  #   IPC::Cmd to invoke subprocesses during the OpenSSL Configure/build steps).
  #   Present on Ubuntu as part of perl-base but NOT installed by default on
  #   Rocky/RHEL 8 — its absence causes a hard BUILD_FAILED for openssl.
  # perl-Time-Piece: provides Time::Piece, required by the OpenSSL Configure
  #   script.  A core Perl module but split into a separate package on Rocky/RHEL
  #   8 and not installed by default — its absence causes BUILD_FAILED for openssl.
  # perl-open: provides the 'open' pragma used by vcpkg port build-aux scripts
  #   (e.g. expand-selected-hashes in libxcrypt).  Not installed by default in
  #   the Rocky 8 container — its absence causes "Can't locate open.pm" failures.
  # perl: the full Perl distribution with every core module.  RHEL 10 splits
  #   even FindBin (used by the OpenSSL Configure script) into its own package,
  #   so listing modules one by one keeps breaking; the explicit entries above
  #   stay for older releases where they are not part of this set.
  PKGS_CODEGEN=(
    nasm
    gperf
    bison
    flex
    file
    perl
    perl-IPC-Cmd
    perl-Time-Piece
    perl-open
  )

  # --- Python (Sphinx documentation) ----------------------------------------
  # python3 / python3-pip: same role as on Debian.
  # python3.12 / python3.12-pip: Rocky/RHEL 8 ships Python 3.6 as the system default,
  #   which is too old for vcpkg's meson port (requires >= 3.10).  python3.12 installs
  #   as a parallel alternative; the post-install section below registers it via
  #   update-alternatives so that `python3` resolves to 3.12 for vcpkg and Sphinx.
  #   Newer RHEL-family releases (e.g. RHEL/OL 10) already ship a
  #   sufficiently new python3 by default and may not even offer a "python3.12"
  #   package, so only request it when the currently active python3 is too old
  #   -- otherwise it shows up as "to install" on every run and can fail outright
  #   on distros where that package doesn't exist.
  #   When python3.12 is already installed (e.g. by the toolchain image) and
  #   already registered as python3, the version check passes, but its pip
  #   still has to be requested: python3-pip only serves the system Python
  #   3.6, and build.sh installs Sphinx with `python3 -m pip`.
  PKGS_PYTHON=(
    python3
    python3-pip
  )
  if python3_too_old; then
    PKGS_PYTHON+=(python3.12 python3.12-pip)
  elif rpm -q python3.12 >/dev/null 2>&1; then
    PKGS_PYTHON+=(python3.12-pip)
  fi

  # --- OpenGL / graphics headers --------------------------------------------
  # mesa-libGL-devel: provides GL/gl.h — RHEL equivalent of libgl-dev
  # mesa-libGLU-devel: provides GL/glu.h — RHEL equivalent of libglu1-mesa-dev
  # mesa-libEGL-devel: provides EGL/egl.h — RHEL equivalent of libegl1-mesa-dev
  # These are in CRB (CodeReady Builder / PowerTools) on Rocky 8.
  PKGS_OPENGL=(
    mesa-libGL-devel
    mesa-libGLU-devel
    mesa-libEGL-devel
  )

  # --- X11 / display system headers -----------------------------------------
  # libX11-devel: core X11 (Xlib.h)
  # libXext-devel: X11 extensions
  # libXrender-devel: XRender extension
  # libXi-devel: XInput extension
  # libXrandr-devel: RandR extension
  # libXcursor-devel: Xcursor
  # libXinerama-devel: Xinerama extension
  # libxkbcommon-devel: keyboard handling (in CRB on Rocky 8)
  # libxkbcommon-x11-devel: xkb-x11 integration (in CRB on Rocky 8)
  # libSM-devel: session management
  # libICE-devel: inter-client exchange
  # Note: there is no separate libx11-xcb package on RHEL — the xcb bridge
  # is included in libX11-devel on this platform.
  PKGS_X11=(
    libX11-devel
    libXext-devel
    libXrender-devel
    libXi-devel
    libXrandr-devel
    libXcursor-devel
    libXinerama-devel
    libxkbcommon-devel
    libxkbcommon-x11-devel
    libSM-devel
    libICE-devel
  )

# --- XCB development headers ----------------------------------------------
  # libxcb-devel: core XCB (xcb/xcb.h) — base protocol headers
  # xcb-util-devel: xcb-util helpers metapackage (CRB)
  # xcb-util-cursor-devel: xcb-cursor (CRB)
  # xcb-util-image-devel: xcb-image — required by Qt xcb syslibs test (CRB)
  # xcb-util-keysyms-devel: xcb-keysyms — required by Qt xcb syslibs test (CRB)
  # xcb-util-renderutil-devel: xcb-renderutil — required by Qt xcb syslibs test (CRB)
  # xcb-util-wm-devel: xcb-wm — required by Qt xcb syslibs test (CRB)
  # Qt 6.12 hard-errors if FEATURE_xcb_syslibs=ON but TEST_xcb_syslibs fails;
  # all packages above must be present for the test to pass.
 PKGS_XCB=(
     libxcb-devel
     xcb-util-devel
     xcb-util-cursor-devel
     xcb-util-image-devel
     xcb-util-keysyms-devel
     xcb-util-renderutil-devel
     xcb-util-wm-devel
   )

  # --- Font and graphics library headers ------------------------------------
  # fontconfig-devel: font configuration — RHEL equivalent of libfontconfig1-dev
  # freetype-devel: font rasterizer — RHEL equivalent of libfreetype-dev
  # harfbuzz-devel: text shaping — RHEL equivalent of libharfbuzz-dev (in CRB)
  PKGS_FONTS=(
    fontconfig-devel
    freetype-devel
    harfbuzz-devel
  )

  # --- D-Bus ----------------------------------------------------------------
  # dbus-devel: RHEL equivalent of libdbus-1-dev
  PKGS_DBUS=(
    dbus-devel
  )

  # --- EGL / Wayland (for Qt Wayland/EGL backend) ---------------------------
  # EGL headers are in mesa-libEGL-devel (already in PKGS_OPENGL above).
  # wayland-devel: RHEL equivalent of libwayland-dev (in CRB)
  # wayland-protocols-devel: RHEL equivalent of wayland-protocols (in CRB)
  PKGS_EGL=(
    wayland-devel
    wayland-protocols-devel
  )

  # --- Input / multimedia device headers ------------------------------------
  # libinput-devel: RHEL equivalent of libinput-dev
  #   NOTE: not available on Oracle Linux 8 (absent from BaseOS/AppStream/EPEL/CRB).
  #   Omitted on OL8; Qt builds without it by falling back to evdev input.
  # systemd-devel: provides libudev.h — RHEL equivalent of libudev-dev
  # alsa-lib-devel: ALSA audio — RHEL equivalent of libasound2-dev
  # pulseaudio-libs-devel: PulseAudio — RHEL equivalent of libpulse-dev
  PKGS_INPUT=()
  if [ "$OS_ID" != "ol" ]; then
    PKGS_INPUT+=(libinput-devel)
  fi
  PKGS_INPUT+=(
    systemd-devel
    alsa-lib-devel
    pulseaudio-libs-devel
  )

  # --- MPI (optional, --hpc flag) -------------------------------------------
  # openmpi-devel: provides mpicxx wrapper and MPI headers.
  #   On Rocky 8 the wrapper lands in /usr/lib64/openmpi/bin/mpicxx and
  #   /usr/lib64/openmpi/bin is NOT on PATH by default.  We add it explicitly
  #   in the post-install section when --hpc is requested.
  # libgomp: OpenMPI's runtime (libmpi.so) links against libgomp for its
  #   atomics/threading fallback (see matching Debian-family comment above).
  PKGS_HPC=(
    openmpi-devel
    libgomp
  )

fi  # end distro-family package list definitions

# =============================================================================
# BUILD PACKAGE LIST
# =============================================================================
ALL_PKGS=(
  "${PKGS_TOOLCHAIN[@]}"
  "${PKGS_AUTOTOOLS[@]}"
  "${PKGS_ARCHIVE[@]}"
  "${PKGS_PATCHELF[@]}"
  "${PKGS_CODEGEN[@]}"
  "${PKGS_PYTHON[@]}"
  "${PKGS_OPENGL[@]}"
  "${PKGS_X11[@]}"
  "${PKGS_XCB[@]}"
  "${PKGS_FONTS[@]}"
  "${PKGS_DBUS[@]}"
  "${PKGS_EGL[@]}"
  "${PKGS_INPUT[@]}"
)

if [ "$INSTALL_HPC" = true ]; then
  ALL_PKGS+=("${PKGS_HPC[@]}")
  log "HPC mode: MPI packages will be included."
fi

if [ "$INSTALL_PKG" = true ]; then
  log "Packaging mode: no extra Linux OS packages are currently required beyond the standard set."
fi

# =============================================================================
# FILTER: ONLY INSTALL WHAT IS MISSING
# =============================================================================
# Use the correct package query tool for each distro family so that dev/header
# packages (which have no binary) are checked correctly.
log "Checking which packages are already installed..."

PKGS_TO_INSTALL=()

if [ "$DISTRO_FAMILY" = "debian" ]; then
  for pkg in "${ALL_PKGS[@]}"; do
    if ! dpkg-query -W -f='${Status}' "$pkg" 2>/dev/null | grep -q "install ok installed"; then
      PKGS_TO_INSTALL+=("$pkg")
    fi
  done
elif [ "$DISTRO_FAMILY" = "rhel" ]; then
  for pkg in "${ALL_PKGS[@]}"; do
    # Some package names (e.g. "python3" on RHEL/Rocky/OL 8, which is only
    # provided virtually by the "python36" module package) never match a
    # plain `rpm -q` by exact name, so this would re-attempt "installing"
    # them on every run even though they are already satisfied. Fall back
    # to --whatprovides, which resolves virtual provides as well.
    if ! rpm -q "$pkg" &>/dev/null && ! rpm -q --whatprovides "$pkg" &>/dev/null; then
      PKGS_TO_INSTALL+=("$pkg")
    fi
  done
fi

if [ ${#PKGS_TO_INSTALL[@]} -eq 0 ]; then
  log "All required packages are already installed. Nothing to do."
  log ""
  log "Run 'bash scripts/build.sh --help' to build UltraScan3."
  exit 0
fi

log ""
log "Packages to install (${#PKGS_TO_INSTALL[@]}):"
for pkg in "${PKGS_TO_INSTALL[@]}"; do
  echo "  $pkg"
done
log ""

# will_exist PATH PACKAGE: true if PATH exists once the packages are installed.
# A dry run installs nothing, so there it also counts packages on the list.
will_exist() {
  [ -e "$1" ] && return 0
  [ "$DRY_RUN" = true ] && [[ " ${PKGS_TO_INSTALL[*]} " == *" $2 "* ]]
}

# True if python3 is too old once the packages are installed. On release 8,
# installing the system Python 3.6 also takes over /usr/bin/python3, unless
# another version was selected there by hand (alternatives in manual mode).
# A dry run has to predict that.
python3_too_old_after_install() {
  python3_too_old && return 0
  [ "$DRY_RUN" = true ] && [ "$OS_MAJOR" = 8 ] \
    && [[ " ${PKGS_TO_INSTALL[*]} " == *" python3 "* ]] \
    && [ "$(command -v python3)" = /usr/bin/python3 ] \
    && ! LC_ALL=C update-alternatives --display python3 2>/dev/null | grep -q 'status is manual'
}

# =============================================================================
# CONFIRMATION (interactive mode only)
# =============================================================================
if [ "$DRY_RUN" = true ]; then
  log "Dry-run mode -- nothing will be changed. Commands that would run:"
elif [ "$NON_INTERACTIVE" = false ]; then
  read -rp "[bootstrap] Proceed with installation? [y/N] " answer
  if [[ ! "$answer" =~ ^[Yy]$ ]]; then
    log "Aborted. No packages were installed."
    exit 0
  fi
fi

# =============================================================================
# INSTALL
# =============================================================================
if [ "$DISTRO_FAMILY" = "debian" ]; then

  log "Updating apt package index..."
  if [ "$NON_INTERACTIVE" = true ]; then
    DEBIAN_FRONTEND=noninteractive run_privileged apt-get update -qq
  else
    run_privileged apt-get update -qq
  fi

  log "Installing packages..."
  # set -e already aborts on a failed apt-get, but a bad package name buries
  # apt's "Unable to locate package" line mid-output -- this wrapper adds a
  # final, unambiguous failure message naming exactly what didn't install
  # (rather than the run silently reporting the same packages missing again
  # on the next invocation, as happened with the now-fixed libtime-piece-perl
  # name above, which never existed as an apt package on any Ubuntu/Debian
  # suite).
  if [ "$NON_INTERACTIVE" = true ]; then
    DEBIAN_FRONTEND=noninteractive run_privileged apt-get install -y \
      --no-install-recommends \
      "${PKGS_TO_INSTALL[@]}" \
      || die "apt-get install failed for: ${PKGS_TO_INSTALL[*]} (check package names for this distro/release)"
  else
    run_privileged apt-get install -y "${PKGS_TO_INSTALL[@]}" \
      || die "apt-get install failed for: ${PKGS_TO_INSTALL[*]} (check package names for this distro/release)"
  fi

elif [ "$DISTRO_FAMILY" = "rhel" ]; then

  # Enable EPEL — provides ninja-build, patchelf, nasm, autoconf-archive
  log "Enabling EPEL repository..."
  if [ "$OS_ID" = "rhel" ]; then
    install_fedora_epel
  else
    run_privileged dnf install -y "$EPEL_PKG"
  fi

  # Enable CRB (CodeReady Builder) — provides mesa-*-devel, xcb-util-*,
  # libxkbcommon-*-devel, harfbuzz-devel, wayland-*-devel, and others.
  # Try each name in CRB_REPOS in turn; warn but continue if none succeed.
  log "Enabling CRB/PowerTools repository..."
  CRB_ENABLED=false
  if [ "$DRY_RUN" = true ]; then
    log "  (tried in this order until one succeeds)"
  fi
  for crb_name in "${CRB_REPOS[@]}"; do
    if run_privileged dnf config-manager --set-enabled "$crb_name" 2>/dev/null; then
      CRB_ENABLED=true
      [ "$DRY_RUN" = true ] && continue
      log "Enabled repo: $crb_name"
      break
    fi
  done
  if [ "$CRB_ENABLED" = false ]; then
    warn "Could not enable the CRB/CodeReady Builder/PowerTools repo. Some packages may not be available."
  fi

  log "Installing packages..."
  run_privileged dnf install -y "${PKGS_TO_INSTALL[@]}"

fi

# =============================================================================
# POST-INSTALL: RHEL GCC TOOLSET 13 ACTIVATION
# =============================================================================
# gcc-toolset-13 installs GCC 13 under /opt/rh/gcc-toolset-13/root/usr/bin/.
# It is NOT on PATH by default — it must be activated via scl or by sourcing
# the enable script.  We write a profile.d snippet so that CC/CXX are set
# for all subsequent shells and subprocesses, and also activate it for the
# current shell session so build-toolchain.sh and build.sh pick it up immediately.
if [ "$DISTRO_FAMILY" = "rhel" ] && will_exist /opt/rh/gcc-toolset-13/enable gcc-toolset-13; then
  GCC13_PROFILE="/etc/profile.d/gcc-toolset-13.sh"
  if [ ! -f "$GCC13_PROFILE" ]; then
    log "Writing gcc-toolset-13 activation to ${GCC13_PROFILE}..."
    write_system_file "$GCC13_PROFILE" <<'EOF'
# Added by UltraScan3 bootstrap-linux.sh
# Activates GCC 13 from gcc-toolset-13 for all shells on Rocky/RHEL 8.
# Rocky 8's default GCC 8.5 cannot build Qt 6.12 (C++17 noexcept failures).
source /opt/rh/gcc-toolset-13/enable
EOF
  fi
  if [ "$DRY_RUN" = false ]; then
    # Activate for the current shell session
    # shellcheck disable=SC1091
    source /opt/rh/gcc-toolset-13/enable
    log "GCC toolset 13 activated: $(g++ --version | head -1)"
  fi
fi

# =============================================================================
# POST-INSTALL: RHEL PYTHON 3.12 ALTERNATIVES
# =============================================================================
# Rocky/RHEL 8 ships Python 3.6 as the system default, which is too old for
# vcpkg's meson port (requires >= 3.10).  python3.12 installs as a parallel
# alternative at /usr/bin/python3.12.  We register it via update-alternatives
# with priority 100 (higher than any typical system alternative) and then
# explicitly set it as the current default so the change takes effect
# immediately in this shell session without relying on priority ordering.
# Only touch update-alternatives (which requires sudo) when the currently
# active python3 is actually too old; otherwise this would re-run on every
# invocation and prompt for sudo even when nothing needs to change.
if [ "$DISTRO_FAMILY" = "rhel" ] && will_exist /usr/bin/python3.12 python3.12; then
  if python3_too_old_after_install; then
    log "Registering python3.12 as the default python3 via update-alternatives..."
    run_privileged update-alternatives --install /usr/bin/python3 python3 /usr/bin/python3.12 100
    run_privileged update-alternatives --set python3 /usr/bin/python3.12
    if [ "$DRY_RUN" = false ]; then
      log "python3 now resolves to: $(python3 --version 2>&1) at $(command -v python3)"
    fi
  else
    log "python3 ($(python3 --version 2>&1)) already satisfies >= 3.10; skipping update-alternatives."
  fi
fi

# =============================================================================
# POST-INSTALL: RHEL MPI PATH FIX
# =============================================================================
# On Rocky/RHEL, openmpi-devel installs mpicxx to /usr/lib64/openmpi/bin/
# which is NOT on PATH by default (unlike Debian where it lands in /usr/bin).
# Add a profile.d snippet so mpicxx is findable in both interactive and
# non-interactive (cron/CI) shells without requiring 'module load mpi'.
if [ "$DISTRO_FAMILY" = "rhel" ] && [ "$INSTALL_HPC" = true ]; then
  MPI_BIN="/usr/lib64/openmpi/bin"
  PROFILE_SNIPPET="/etc/profile.d/openmpi.sh"
  if will_exist "$MPI_BIN" openmpi-devel && [ ! -f "$PROFILE_SNIPPET" ]; then
    log "Adding OpenMPI to PATH via ${PROFILE_SNIPPET}..."
    write_system_file "$PROFILE_SNIPPET" <<'EOF'
# Added by UltraScan3 bootstrap-linux.sh
# Makes mpicxx/mpirun available without 'module load mpi'
export PATH="/usr/lib64/openmpi/bin:$PATH"
export LD_LIBRARY_PATH="/usr/lib64/openmpi/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
EOF
    # Also export for the current shell session so the verification below works
    export PATH="${MPI_BIN}:$PATH"
    export LD_LIBRARY_PATH="/usr/lib64/openmpi/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    if [ "$DRY_RUN" = false ]; then
      log "OpenMPI PATH configured. Future shells will pick this up automatically."
    fi
  elif [ -d "$MPI_BIN" ]; then
    # Snippet already exists — ensure current shell can still find mpicxx
    export PATH="${MPI_BIN}:$PATH"
  fi
fi

if [ "$DRY_RUN" = true ]; then
  log ""
  log "Dry run complete. Nothing was changed."
  exit 0
fi

# =============================================================================
# POST-INSTALL VERIFICATION
# =============================================================================
log ""
log "Verifying key tools..."

VERIFY_TOOLS=(cmake ninja g++ git autoconf autoreconf aclocal automake libtoolize nasm gperf bison flex python3)
if [ "$INSTALL_HPC" = true ]; then
  VERIFY_TOOLS+=(mpicxx)
fi

MISSING_AFTER=()
for tool in "${VERIFY_TOOLS[@]}"; do
  if ! command -v "$tool" &>/dev/null; then
    MISSING_AFTER+=("$tool")
  fi
done

if [ ${#MISSING_AFTER[@]} -ne 0 ]; then
  warn "The following tools are still not on PATH after installation:"
  for tool in "${MISSING_AFTER[@]}"; do
    warn "  $tool"
  done
  warn "This may indicate a PATH issue or a package name mismatch on this distro."
  warn "Build may fail. Please investigate before running build.sh."
else
  log "All key tools verified on PATH."
fi

# =============================================================================
# DONE
# =============================================================================
log ""
log "Bootstrap complete."
log ""
log "Next steps:"
log "  1. Run 'bash scripts/build.sh --help' to see build options."
log "  2. First build: 'bash scripts/build.sh --qt6'  (or --qt5)"
log "     (vcpkg will build all library dependencies; allow 30-45 minutes)"
