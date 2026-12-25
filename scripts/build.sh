#!/usr/bin/env bash
set -euo pipefail

echo "=========================================="
echo "UltraScan3 Build Setup"
echo "=========================================="
echo "NOTE: First build takes 30-45 minutes."
echo "      Dependencies are cached after that."
echo ""

# Detect if running in CI
if [ "${CI:-false}" = "true" ]; then
  echo "Running in CI environment"
  NON_INTERACTIVE=true
else
  NON_INTERACTIVE=false
fi

# =============================================================================
# PARSE COMMAND LINE OPTIONS
# =============================================================================
REBUILD=false          # --rebuild: wipe build dir only (tier 1)
CLEAN=false            # --clean:   wipe build dir + vcpkg installed/ for triplet (tier 2)
PURGE_CACHE=false      # --purge-cache: additive to --clean, also wipes binary cache (tier 3)
BUILD_PKG=false        # --pkg: build platform-native package
BUILD_TARGET=""        # --target: build only this target (and what it needs)
BUILD_CONFIGURATION="release"
PROFILE="APP"          # default profile
QT_VARIANT="qt6"       # qt6 | qt5
ARCH=""
US3_VCPKG_ROOT="${US3_VCPKG_ROOT:-}"
DEFAULT_DEBUG_TEXT_SET=false
if [ "${US3_DEFAULT_DEBUG_TEXT+x}" = "x" ]; then
  DEFAULT_DEBUG_TEXT="$US3_DEFAULT_DEBUG_TEXT"
  DEFAULT_DEBUG_TEXT_SET=true
else
  DEFAULT_DEBUG_TEXT=""
fi

# Parse options
while [[ $# -gt 0 ]]; do
  case $1 in
    --debug)        BUILD_CONFIGURATION="debug"; shift ;;
    --rebuild)      REBUILD=true;               shift ;;
    --clean)        CLEAN=true;                 shift ;;
    --purge-cache)  PURGE_CACHE=true;            shift ;;
    --qt6)          QT_VARIANT="qt6";           shift ;;
    --qt5)          QT_VARIANT="qt5";           shift ;;
    --arch)
      ARCH="$2"; shift 2
      if [[ "$ARCH" != "x64" && "$ARCH" != "arm64" ]]; then
        echo "ERROR: --arch must be x64 or arm64"
        exit 1
      fi
      ;;
    --vcpkg-root)
      US3_VCPKG_ROOT="$2"; shift 2
      ;;
    --default-debug-text)
      DEFAULT_DEBUG_TEXT="$2"
      DEFAULT_DEBUG_TEXT_SET=true
      shift 2
      ;;
    --pkg)
      BUILD_PKG=true
      shift
      ;;
    --target)
      BUILD_TARGET="$2"; shift 2
      if [ -z "$BUILD_TARGET" ]; then
        echo "ERROR: --target needs a target name"
        exit 1
      fi
      ;;
    --help)
      echo "Usage: $0 [OPTIONS] [PROFILE]"
      echo ""
      echo "OPTIONS:"
      echo "  --debug              Build APP or TEST with debug symbols and no optimization."
      echo "                         Dependencies retain the triplet's build configuration."
      echo "  --rebuild            Tier 1: removes the CMake build directory only,"
      echo "                         keeping its vcpkg_installed/ dependencies."
      echo "                         Fast - vcpkg packages are untouched. Use when you"
      echo "                         want a clean UltraScan recompile. Does NOT repair"
      echo "                         damaged packages: vcpkg still records them as"
      echo "                         installed and will not refetch. Use --clean."
      echo "  --clean              Tier 2: removes build dir + vcpkg buildtrees + the"
      echo "                         installed packages for the active triplet."
      echo "                         Forces vcpkg to reinstall all dependencies."
      echo "                         Required after vcpkg.json feature changes."
      echo "  --clean --purge-cache Tier 3: same as --clean plus wipes the binary cache"
      echo "                         (~/.vcpkg-cache). Forces full recompile from source."
      echo "                         Use when switching compilers or suspecting cache"
      echo "                         corruption."
      echo "  --pkg                Build platform-native package:"
      echo "                         macOS   -> PKG installer (installs to /Applications/UltraScan3)"
      echo "                                    Output: build/<preset>/UltraScan3-<version>-macOS.pkg"
      echo "                         Linux   -> portable tar.xz archive (xz-compressed)"
      echo "                                    Output: build/<preset>/UltraScan3-<version>-Linux-<arch>.tar.xz"
      echo "  --target <name>      Build only this CMake target and its dependencies,"
      echo "                         such as us_gmp_sign_bundle. Not with --pkg."
      echo "  --qt6                Build with Qt6 + Qwt6.3.0 [default on macOS]"
      echo "  --qt5                Build with Qt5 + Qwt6.3.0 [Linux only]"
      echo "  --arch x64           Target x64 architecture [default: auto-detect]"
      echo "  --arch arm64         Target ARM64 architecture"
      echo "  --vcpkg-root <path>  Path to vcpkg installation"
      echo "  --default-debug-text <list>  Default debug_text entries baked into binaries"
      echo "                         (comma-separated, e.g. SimFloat=on,SimFloatNNLS=on;"
      echo "                         kept in the CMake cache by later configures that omit it;"
      echo "                         --default-debug-text \"\" clears it)"
      echo "  --help               Show this help message"
      echo ""
      echo "PROFILE:"
      echo "  APP           Desktop/user build (GUI + programs + DB) [default]"
      echo "  TEST          Dev/CI build (programs + tests, prefer static libs)"
      echo "  HPC           Headless / no DB / no GUI"
      echo ""
      echo "VCPKG LOCATION (in order of priority):"
      echo "  1. --vcpkg-root <path> argument"
      echo "  2. US3_VCPKG_ROOT environment variable"
      echo "  3. vcpkg/ directory inside the source tree"
      echo "  4. \$HOME/vcpkg (default)"
      echo ""
      echo "EXAMPLES:"
      echo "  $0                        # Build only"
      echo "  $0 TEST                   # Build with TEST profile"
      echo "  $0 --rebuild              # Wipe build dir, rebuild UltraScan only"
      echo "  $0 --clean                # Full dep reinstall (after vcpkg.json changes)"
      echo "  $0 --clean --purge-cache  # Nuke everything, recompile deps from source"
      echo "  $0 --clean TEST           # Clean build with TEST profile"
      echo "  $0 --pkg                  # build + platform-native package"
      echo "  $0 --clean --pkg          # clean build + platform-native package"
      echo ""
      echo "ENVIRONMENT VARIABLES:"
      echo "  US3_BUILD_JOBS      Override number of parallel build jobs"
      echo "  US3_VCPKG_JOBS      Override dependency-only parallel build jobs"
      echo "  US3_VCPKG_ROOT      Override vcpkg location (default: \$HOME/vcpkg)"
      echo "  US3_VCPKG_CACHE     Override binary cache path (default: \$HOME/.vcpkg-cache)"
      echo "  US3_VCPKG_DOWNLOADS Override downloads cache path"
      echo "  US3_SCRATCH_ROOT    Override Linux CI scratch root"
      echo "  US3_DEFAULT_DEBUG_TEXT  Default debug_text entries baked into binaries"
      exit 0
      ;;
    [Aa][Pp][Pp]|[Tt][Ee][Ss][Tt]|[Hh][Pp][Cc])
      PROFILE="$(echo "$1" | tr '[:lower:]' '[:upper:]')"
      shift
      ;;
    *)
      echo "ERROR: Unknown option: $1"
      echo "Run '$0 --help' for usage information"
      exit 1
      ;;
  esac
done

# =============================================================================
# PLATFORM DETECTION
# =============================================================================
if [[ "$OSTYPE" == "darwin"* ]]; then
  PLATFORM="macOS"
  PLATFORM_PREFIX="macos"
elif [[ "$OSTYPE" == "linux-gnu"* || "$(uname -s)" == "Linux" ]]; then
  PLATFORM="Linux"
  PLATFORM_PREFIX="linux"
elif [[ "$OSTYPE" == "msys" || "$OSTYPE" == "cygwin" ]]; then
  echo "ERROR: On Windows, use scripts/build.ps1 or scripts/build.bat instead of build.sh"
  exit 1
else
  _UNAME=$(uname -s 2>/dev/null || echo "unknown")
  echo "ERROR: Unsupported platform: OSTYPE=${OSTYPE:-unset}, uname=${_UNAME}"
  exit 1
fi

QT_VERSION_LABEL=""
case "$QT_VARIANT" in
  qt6)         QT_VERSION_LABEL="Qt6 (Qwt 6.3.0)" ;;
  qt5)         QT_VERSION_LABEL="Qt5 (Qwt 6.3.0)" ;;
esac

echo "Selected build profile : ${PROFILE}"
echo "Selected Qt variant    : ${QT_VERSION_LABEL}"
if [ "$REBUILD" = true ]; then
  echo "Rebuild requested      : --rebuild (build dir only)"
fi
if [ "$CLEAN" = true ]; then
  echo "Clean requested        : --clean (build dir + vcpkg installed/ for triplet)"
fi
if [ "$PURGE_CACHE" = true ]; then
  echo "Purge cache requested  : --purge-cache (binary cache will also be wiped)"
fi
if [ "$BUILD_PKG" = true ]; then
  echo "Installer requested    : --pkg"
fi
if [ -n "$BUILD_TARGET" ]; then
  if [ "$BUILD_PKG" = true ]; then
    echo "ERROR: --target builds one target; it cannot be combined with --pkg"
    exit 1
  fi
  echo "Target requested       : ${BUILD_TARGET}"
fi
echo ""

# =============================================================================
# ARCHITECTURE DETECTION
# =============================================================================
if [ -z "$ARCH" ]; then
  MACHINE=$(uname -m)
  if [ "$MACHINE" = "arm64" ] || [ "$MACHINE" = "aarch64" ]; then
    ARCH="arm64"
  else
    ARCH="x64"
  fi
  echo "Auto-detected architecture: $ARCH"
else
  echo "Architecture (specified)  : $ARCH"
fi

# =============================================================================
# DERIVE CONFIGURE AND BUILD PRESET NAMES
# =============================================================================
ARM64_SUFFIX=""
X64_SUFFIX=""

if [[ "$PLATFORM" == "macOS" && "$ARCH" == "x64" ]]; then
  X64_SUFFIX="-x64"
fi

# HPC on Linux and macOS uses dedicated presets (separate binary dir, no GUI)
if [[ "$PROFILE" == "HPC" && ( "$PLATFORM" == "Linux" || "$PLATFORM" == "macOS" ) ]]; then
  if [ "$BUILD_CONFIGURATION" = "debug" ]; then
    echo "ERROR: --debug is supported for APP and TEST; HPC has release presets only."
    exit 1
  fi
  CONFIGURE_PRESET="${PLATFORM_PREFIX}-hpc-release-${QT_VARIANT}${X64_SUFFIX}"
else
  CONFIGURE_PRESET="${PLATFORM_PREFIX}-${BUILD_CONFIGURATION}-${QT_VARIANT}${ARM64_SUFFIX}${X64_SUFFIX}"
fi
BUILD_PRESET="build-${CONFIGURE_PRESET}"

echo "Platform               : $PLATFORM ($ARCH)"
echo "Configure preset       : $CONFIGURE_PRESET"
echo "Build preset           : $BUILD_PRESET"
echo ""

# Qt5 is not supported on macOS — the vcpkg qt5-base port does not install
# headers correctly on macOS. Use --qt6 for macOS builds.
if [ "$PLATFORM" = "macOS" ] && [[ "$QT_VARIANT" == qt5* ]]; then
  echo "ERROR: Qt5 builds are not supported on macOS."
  echo "  The vcpkg qt5-base port does not correctly install headers on macOS."
  echo "  Use --qt6 instead:  $0 --qt6"
  exit 1
fi

# =============================================================================
# DETERMINE BUILD PARALLELISM
# =============================================================================
if [ "$PLATFORM" = "macOS" ]; then
  CORES=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
elif [ "$PLATFORM" = "Linux" ]; then
  CORES=$(nproc 2>/dev/null || echo 4)
else
  CORES=${NUMBER_OF_PROCESSORS:-4}
fi

if [ -n "${US3_BUILD_JOBS:-}" ]; then
  # Explicit override always wins
  BUILD_JOBS="$US3_BUILD_JOBS"
elif [ "${CI:-false}" = "true" ]; then
  BUILD_JOBS="$CORES"
else
  # Local builds: leave ~10% headroom to keep the machine usable
  BUILD_JOBS=$((CORES * 9 / 10))
  if [ "$BUILD_JOBS" -lt 1 ]; then
    BUILD_JOBS=1
  fi
fi

echo "Detected $CORES cores; using $BUILD_JOBS parallel build jobs."
echo ""

VCPKG_BUILD_JOBS="${US3_VCPKG_JOBS:-$BUILD_JOBS}"
export VCPKG_MAX_CONCURRENCY="$VCPKG_BUILD_JOBS"

# =============================================================================
# SCRIPT_DIR / SOURCE_DIR
# Defined early so bootstrap scripts can be located relative to this script.
# =============================================================================
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

# =============================================================================
# MACOS CI DISK MANAGEMENT
# macOS runners come with large preinstalled tools (Xcode simulators, etc.)
# that consume significant disk. Free them before the build in CI.
# =============================================================================
if [ "$PLATFORM" = "macOS" ] && [ "${GITHUB_ACTIONS:-false}" = "true" ] \
   && [ "${RUNNER_ENVIRONMENT:-}" = "github-hosted" ]; then
  echo "=========================================="
  echo "macOS disk preflight"
  echo "=========================================="
  df -h
  echo "Freeing large preinstalled tool stacks not needed for UltraScan..."
  # Xcode iOS/watchOS/tvOS simulators — largest single consumer (~20 GB)
  sudo rm -rf /Library/Developer/CoreSimulator/Profiles/Runtimes || true
  # Android SDK
  sudo rm -rf /usr/local/lib/android || true
  # .NET
  sudo rm -rf /usr/local/share/dotnet || true
  # Homebrew packages not needed for our build
  brew uninstall --force --ignore-dependencies azure-cli google-cloud-sdk || true
  echo ""
  echo "Disk after cleanup:"
  df -h
  echo ""
fi

# =============================================================================
# LINUX CI SCRATCH / DISK MANAGEMENT
# On GitHub-hosted Ubuntu runners, root disk space is tight. Put large mutable
# build state on scratch storage in CI when possible.
# =============================================================================
US3_SCRATCH_ROOT="${US3_SCRATCH_ROOT:-}"

if [ "$PLATFORM" = "Linux" ]; then
  echo "=========================================="
  echo "Linux disk preflight"
  echo "=========================================="
  df -h

  if [ "${CI:-false}" = "true" ]; then
    # CI=true is also used by local automation. Only disposable hosted runners
    # may remove preinstalled tools from outside the build directory.
    if [ "${GITHUB_ACTIONS:-false}" = "true" ] \
       && [ "${RUNNER_ENVIRONMENT:-}" = "github-hosted" ]; then
      echo "Freeing large preinstalled tool stacks not needed for UltraScan..."
      SUDO=""; [ "$(id -u)" != "0" ] && SUDO="sudo"
      $SUDO rm -rf /usr/share/dotnet || true
      $SUDO rm -rf /opt/ghc || true
      $SUDO rm -rf /usr/local/lib/android || true
      $SUDO rm -rf /opt/hostedtoolcache/CodeQL || true
      echo ""
      echo "Disk after cleanup:"
      df -h
    fi

    # In CI, prefer /mnt only if it is actually a different filesystem.
    if [ -z "$US3_SCRATCH_ROOT" ]; then
      if [ -d /mnt ] && [ "$(stat -c '%d' / 2>/dev/null || echo x)" != "$(stat -c '%d' /mnt 2>/dev/null || echo x)" ]; then
        US3_SCRATCH_ROOT="/mnt/us3"
      else
        US3_SCRATCH_ROOT="$HOME/us3-scratch"
      fi
    fi
  fi

  # Only create scratch directories when a scratch root is actually in use.
  if [ -n "$US3_SCRATCH_ROOT" ]; then
    mkdir -p "$US3_SCRATCH_ROOT"/{vcpkg-cache,vcpkg-downloads,build}
    echo "Using Linux scratch root: $US3_SCRATCH_ROOT"
  else
    echo "Using standard Linux home-directory paths."
  fi
  echo ""
fi

# =============================================================================
# PLATFORM BOOTSTRAP
# macOS readiness is owned by bootstrap-macos.sh.
# Linux OS/package readiness is owned by bootstrap-linux.sh.
# =============================================================================
if [ "$PLATFORM" = "macOS" ]; then
  _BOOTSTRAP="${SCRIPT_DIR}/bootstrap-macos.sh"
  if [ ! -f "$_BOOTSTRAP" ]; then
    echo "ERROR: bootstrap-macos.sh not found at $_BOOTSTRAP"
    echo "Please ensure scripts/bootstrap-macos.sh exists in the repository."
    exit 1
  fi

  _BOOTSTRAP_ARGS=()
  [ "$PROFILE" = "HPC" ] && _BOOTSTRAP_ARGS+=("--hpc")
  [ "$BUILD_PKG" = true ] && [ "$PROFILE" != "HPC" ] && _BOOTSTRAP_ARGS+=("--pkg")

  if [ ${#_BOOTSTRAP_ARGS[@]} -gt 0 ]; then
    bash "$_BOOTSTRAP" "${_BOOTSTRAP_ARGS[@]}"
  else
    bash "$_BOOTSTRAP"
  fi
  echo ""

elif [ "$PLATFORM" = "Linux" ]; then
  _BOOTSTRAP="${SCRIPT_DIR}/bootstrap-linux.sh"
  if [ ! -f "$_BOOTSTRAP" ]; then
    echo "ERROR: bootstrap-linux.sh not found at $_BOOTSTRAP"
    echo "Please ensure scripts/bootstrap-linux.sh exists in the repository."
    exit 1
  fi

  _BOOTSTRAP_ARGS=()
  [ "$PROFILE" = "HPC" ] && _BOOTSTRAP_ARGS+=("--hpc")
  [ "$BUILD_PKG" = true ] && [ "$PROFILE" != "HPC" ] && _BOOTSTRAP_ARGS+=("--pkg")

  if [ ${#_BOOTSTRAP_ARGS[@]} -gt 0 ]; then
    bash "$_BOOTSTRAP" "${_BOOTSTRAP_ARGS[@]}"
  else
    bash "$_BOOTSTRAP"
  fi
  echo ""

  # ---------------------------------------------------------------------------
  # RHEL/Rocky 8: activate GCC 13 for this shell session.
  # bootstrap-linux.sh writes /etc/profile.d/gcc-toolset-13.sh but profile.d
  # is not sourced in non-login CI shells — source the enable script directly.
  if [ -f /opt/rh/gcc-toolset-13/enable ]; then
    # shellcheck disable=SC1091
    source /opt/rh/gcc-toolset-13/enable
    echo "GCC toolset 13 activated: $(g++ --version | head -1)"
    # Export CC/CXX explicitly so vcpkg's inner CMake invocations and Qt5's
    # qmake configure script both pick up GCC 13 rather than re-detecting
    # the compiler from PATH (which can race with system /usr/bin/cc).
    GCC13_BIN=/opt/rh/gcc-toolset-13/root/usr/bin
    export CC="${GCC13_BIN}/gcc"
    export CXX="${GCC13_BIN}/g++"
    export AR="${GCC13_BIN}/ar"
    export NM="${GCC13_BIN}/nm"
    export RANLIB="${GCC13_BIN}/ranlib"
    export STRIP="${GCC13_BIN}/strip"
    echo "CC=${CC}  CXX=${CXX}"
  fi

  # ---------------------------------------------------------------------------
  # RHEL/Rocky 8: add OpenMPI to PATH for HPC builds.
  # openmpi-devel installs mpicxx to /usr/lib64/openmpi/bin/ which is not
  # on PATH by default. profile.d is not sourced in non-login CI shells.
  # PKG_CONFIG_PATH must include the OpenMPI pkgconfig dir so that CMake's
  # FindMPI can resolve the 'mpi-cxx' pkg-config module; without it,
  # find_package(MPI REQUIRED CXX) fails even when mpicxx is on PATH.
  # MPI_CXX_COMPILER is exported as a hint so FindMPI uses the wrapper
  # directly rather than relying solely on pkg-config.
  if [ "$PROFILE" = "HPC" ] && [ -d /usr/lib64/openmpi/bin ]; then
    export PATH="/usr/lib64/openmpi/bin:${PATH}"
    export LD_LIBRARY_PATH="/usr/lib64/openmpi/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    export PKG_CONFIG_PATH="/usr/lib64/openmpi/lib/pkgconfig${PKG_CONFIG_PATH:+:${PKG_CONFIG_PATH}}"
    export MPI_CXX_COMPILER="/usr/lib64/openmpi/bin/mpicxx"
    echo "OpenMPI PATH added: $(command -v mpicxx 2>/dev/null || echo NOT FOUND)"
    echo "PKG_CONFIG_PATH: ${PKG_CONFIG_PATH}"
  fi

  # ---------------------------------------------------------------------------
  # RHEL/Rocky 8: Python 3.6 is the system default but vcpkg's meson port
  # requires >= 3.10. bootstrap-linux.sh registers python3.12 via
  # update-alternatives, but that only affects that shell's hash table.
  # Create a shim in a temp dir so every subprocess (including cmake/vcpkg)
  # sees python3 >= 3.12 without needing a new login shell.
  # Only shim when the active python3 is too old: distros whose python3 is
  # already 3.12 (e.g. Ubuntu 24.04) also ship /usr/bin/python3.12, and a
  # shim there would shadow an activated venv/conda python3, sending the
  # Sphinx `python3 -m pip install` below to the system interpreter.
  if [ -x /usr/bin/python3.12 ] && \
     ! python3 -c 'import sys; sys.exit(0 if sys.version_info[:2] >= (3, 10) else 1)' 2>/dev/null; then
    _PYTHON_SHIM_DIR="$(mktemp -d)"
    # A wrapper, not a symlink: through a symlink sys.executable would be the
    # temp path, and pip writes it into the shebang of every script it installs
    # (sphinx-build), which then breaks once this temp dir is gone.
    printf '#!/bin/sh\nexec /usr/bin/python3.12 "$@"\n' > "${_PYTHON_SHIM_DIR}/python3"
    chmod +x "${_PYTHON_SHIM_DIR}/python3"
    export PATH="${_PYTHON_SHIM_DIR}:${PATH}"
    echo "python3 shimmed to: $(python3 --version 2>&1)"
  fi
fi

# =============================================================================
# VCPKG SETUP
# Priority: --vcpkg-root arg > US3_VCPKG_ROOT env > source-tree vcpkg > ~/vcpkg
# =============================================================================
if [ -n "$US3_VCPKG_ROOT" ]; then
  echo "Using vcpkg from --vcpkg-root argument: $US3_VCPKG_ROOT"
elif [ -n "${US3_VCPKG_ROOT:-}" ]; then
  US3_VCPKG_ROOT="${US3_VCPKG_ROOT}"
  echo "Using vcpkg from US3_VCPKG_ROOT environment variable: $US3_VCPKG_ROOT"
elif [ -f "${SOURCE_DIR}/vcpkg/bootstrap-vcpkg.sh" ]; then
  US3_VCPKG_ROOT="${SOURCE_DIR}/vcpkg"
  echo "Using vcpkg from source tree: $US3_VCPKG_ROOT"
else
  if [ "$PLATFORM" = "Linux" ] && [ "${CI:-false}" = "true" ] && [ -n "${US3_SCRATCH_ROOT:-}" ]; then
    US3_VCPKG_ROOT="$US3_SCRATCH_ROOT/vcpkg"
  else
    US3_VCPKG_ROOT="$HOME/vcpkg"
  fi
  echo "Using vcpkg from default location: $US3_VCPKG_ROOT"
fi

echo ""

if [ -d "$US3_VCPKG_ROOT" ] && [ ! -d "$US3_VCPKG_ROOT/.git" ]; then
  echo "ERROR: $US3_VCPKG_ROOT exists but is not a vcpkg git clone."
  echo "Set --vcpkg-root or US3_VCPKG_ROOT to a valid vcpkg path."
  exit 1
fi

if [ ! -d "$US3_VCPKG_ROOT/.git" ]; then
  echo "vcpkg not found at $US3_VCPKG_ROOT, cloning..."
  git clone https://github.com/microsoft/vcpkg.git "$US3_VCPKG_ROOT"
fi

# Pin the ports and vcpkg executable to the manifest baseline.
US3_VCPKG_PIN="$(python3 -c \
  "import json,sys;print(json.load(open(sys.argv[1]))['builtin-baseline'])" \
  "${SOURCE_DIR}/vcpkg.json" 2>/dev/null || echo "")"

if [ -n "$US3_VCPKG_PIN" ]; then
  CURRENT_VCPKG="$(git -C "$US3_VCPKG_ROOT" rev-parse HEAD 2>/dev/null || echo "")"
  if [ "$CURRENT_VCPKG" != "$US3_VCPKG_PIN" ]; then
    echo "Pinning vcpkg to ${US3_VCPKG_PIN} (was ${CURRENT_VCPKG:-unknown})"
    if ! git -C "$US3_VCPKG_ROOT" cat-file -e "${US3_VCPKG_PIN}^{commit}" 2>/dev/null; then
      git -C "$US3_VCPKG_ROOT" fetch --quiet origin "$US3_VCPKG_PIN" 2>/dev/null \
        || git -C "$US3_VCPKG_ROOT" fetch --quiet origin
    fi
    # Report common checkout failures with actionable context.
    if ! git -C "$US3_VCPKG_ROOT" checkout --quiet --detach "$US3_VCPKG_PIN"; then
      echo "" >&2
      echo "ERROR: could not check out pinned vcpkg commit ${US3_VCPKG_PIN}" >&2
      echo "       in $US3_VCPKG_ROOT." >&2
      echo "" >&2
      echo "       This build pins vcpkg to vcpkg.json's builtin-baseline." >&2
      echo "       Common causes:" >&2
      echo "         - local modifications in the vcpkg clone (git -C \"$US3_VCPKG_ROOT\" status)" >&2
      echo "         - the clone is shared with another project that needs a different commit" >&2
      echo "" >&2
      echo "       Fix the clone, or point this build at a private one:" >&2
      echo "         US3_VCPKG_ROOT=\$HOME/vcpkg-us3 $0 ..." >&2
      exit 1
    fi
    # The tool must match the checkout it was built from.
    rm -f "$US3_VCPKG_ROOT/vcpkg"
  fi
else
  echo "WARNING: could not read builtin-baseline from vcpkg.json;" >&2
  echo "         using whatever is checked out at $US3_VCPKG_ROOT." >&2
fi

if [ ! -x "$US3_VCPKG_ROOT/vcpkg" ]; then
  echo ""
  echo "Bootstrapping vcpkg at $US3_VCPKG_ROOT..."

  # -disableMetrics suppresses the telemetry consent prompt which can
  # stall non-interactive CI environments on first bootstrap.
  "$US3_VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
fi

export VCPKG_ROOT="$US3_VCPKG_ROOT"

# Not set here: vcpkg's manifest-mode default puts packages in the build tree,
# so profiles cannot uninstall each other's. Read back from CMakeCache below.
unset VCPKG_INSTALLED_DIR

# Allow explicit override of the binary cache location via env var.
# In Linux CI, prefer the scratch root when available to reduce pressure on
# the runner's root filesystem. Otherwise default to ~/.vcpkg-cache.
if [ -n "${US3_VCPKG_CACHE:-}" ]; then
  US3_VCPKG_CACHE="$US3_VCPKG_CACHE"
elif [ "$PLATFORM" = "Linux" ] && [ "${CI:-false}" = "true" ] && [ -n "${US3_SCRATCH_ROOT:-}" ]; then
  US3_VCPKG_CACHE="$US3_SCRATCH_ROOT/vcpkg-cache"
else
  US3_VCPKG_CACHE="$HOME/.vcpkg-cache"
fi

mkdir -p "$US3_VCPKG_CACHE"
if [ -n "${VCPKG_BINARY_SOURCES:-}" ]; then
  echo "Using caller-provided vcpkg binary cache sources"
else
  export VCPKG_BINARY_SOURCES="clear;files,$US3_VCPKG_CACHE,readwrite"
  echo "Using local vcpkg binary cache: $US3_VCPKG_CACHE"
fi

if [ -n "${US3_VCPKG_DOWNLOADS:-}" ]; then
  US3_VCPKG_DOWNLOADS="$US3_VCPKG_DOWNLOADS"
elif [ "$PLATFORM" = "Linux" ] && [ "${CI:-false}" = "true" ] && [ -n "${US3_SCRATCH_ROOT:-}" ]; then
  US3_VCPKG_DOWNLOADS="$US3_SCRATCH_ROOT/vcpkg-downloads"
else
  US3_VCPKG_DOWNLOADS="$HOME/vcpkg-downloads"
fi

mkdir -p "$US3_VCPKG_DOWNLOADS"
export US3_VCPKG_DOWNLOADS
export VCPKG_DOWNLOADS="$US3_VCPKG_DOWNLOADS"

# Reduce peak disk usage during vcpkg dependency builds.
#
# Separate options with ';', not spaces: this reaches vcpkg through
# -DVCPKG_INSTALL_OPTIONS, and vcpkg.cmake expands it as a CMake *list*. A
# space-separated value is a single list element, so vcpkg would receive
# "--clean-after-build --only-binarycaching" as one argument and reject it.
export VCPKG_INSTALL_OPTIONS="--clean-after-build"

# =============================================================================
# Binary-cache enforcement.
#
# Ordinary binary caching falls back to building from source on a miss, which
# is what a developer wants and what turns a ten-minute CI build into a
# multi-hour one. --only-binarycaching makes a miss fail instead.
#
# The flag is NOT set here by policy. scripts/fetch-toolchain.sh sets
# US3_REQUIRE_BINARY_CACHE=true only for container targets, where the compiler
# and CMake -- both inputs to vcpkg's ABI hash -- are pinned inside the image,
# so a miss can only mean the toolchain is incomplete. On macOS and Windows the
# compiler comes from the runner image and can change under us, so a miss there
# is an expected maintenance event and must stay recoverable.
#
# Local builds never set it and keep building from source as before.
# =============================================================================
if [ "${US3_REQUIRE_BINARY_CACHE:-false}" = "true" ]; then
  VCPKG_INSTALL_OPTIONS="${VCPKG_INSTALL_OPTIONS};--only-binarycaching"
  export VCPKG_INSTALL_OPTIONS
  echo "Binary cache enforced: dependencies must come from the pinned toolchain."
fi

if [ "$PLATFORM" = "Linux" ] && [ "${CI:-false}" = "true" ]; then
  echo "=========================================="
  echo "Scratch / cache diagnostics"
  echo "=========================================="
  df -h
  echo "scratch root: ${US3_SCRATCH_ROOT:-<unset>}"
  stat -c '%d %n' / /mnt "$HOME" "${US3_SCRATCH_ROOT:-$HOME}" 2>/dev/null || true
  du -sh "$US3_VCPKG_CACHE" "$US3_VCPKG_DOWNLOADS" 2>/dev/null || true
  echo ""
fi

VCPKG_TOOLCHAIN_FILE="$US3_VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
if [ ! -f "$VCPKG_TOOLCHAIN_FILE" ]; then
  echo "ERROR: vcpkg toolchain file not found at $VCPKG_TOOLCHAIN_FILE"
  exit 1
fi

echo "vcpkg ready."
echo ""

# =============================================================================
# CLEAN / REBUILD (tiered)
#
#  --rebuild       Tier 1 : build dir only
#  --clean         Tier 2 : build dir + vcpkg buildtrees + installed/ for triplet
#  --purge-cache   Tier 3 : additive to --clean; also wipes ~/.vcpkg-cache
# =============================================================================

# Helper: derive the vcpkg triplet for the current platform/arch combination.
# Must match what the CMake presets pass as VCPKG_TARGET_TRIPLET.
_derive_triplet() {
  # These names must exactly match what toolchain.cmake sets as VCPKG_TARGET_TRIPLET.
  # Linux arm64 uses a custom static triplet; Linux x64 uses vcpkg's built-in dynamic one.
  if [ "$PLATFORM" = "Linux" ]; then
    [ "$ARCH" = "arm64" ] && echo "arm64-linux" || echo "x64-linux-dynamic"
  elif [ "$PLATFORM" = "macOS" ]; then
    [ "$ARCH" = "arm64" ] && echo "arm64-osx-dynamic" || echo "x64-osx-dynamic"
  else
    echo ""
  fi
}

# _remove_build_dir [keep-deps]
#
# vcpkg installs into build/<preset>/vcpkg_installed, so a plain rm -rf would
# take the dependencies with it. Tier 1 passes keep-deps to hold to its
# documented promise that vcpkg packages are untouched; tier 2 does not, which
# is what --clean means.
_remove_build_dir() {
  local build_dir="build/$CONFIGURE_PRESET"
  local keep_deps="${1:-}"

  if [ ! -d "$build_dir" ]; then
    echo "Build directory does not exist: $build_dir"
    return
  fi

  if [ "$keep_deps" = "keep-deps" ] && [ -d "$build_dir/vcpkg_installed" ]; then
    echo "Removing build directory (keeping vcpkg_installed): $build_dir"
    find "$build_dir" -mindepth 1 -maxdepth 1 ! -name vcpkg_installed -exec rm -rf {} +
  else
    echo "Removing build directory: $build_dir"
    rm -rf "$build_dir"
  fi
}

# Installed packages live in build/<preset>/vcpkg_installed and go with the
# build dir. The shared buildtrees, and any legacy tree left over from when
# packages did live under VCPKG_ROOT, are what remain to clean here.
_remove_vcpkg_triplet() {
  local _triplet

  if [ -d "$US3_VCPKG_ROOT/buildtrees" ]; then
    echo "Removing vcpkg buildtrees..."
    rm -rf "$US3_VCPKG_ROOT/buildtrees"
  fi

  # Legacy shared tree, from before packages moved into the build tree:
  # toolchain.cmake drops the stale cache entry but cannot delete the tree.
  # Bookkeeping goes unconditionally -- stale 'half-installed' entries outlive a
  # triplet dir removed by an earlier clean and make vcpkg fail on pkgconfig
  # files no longer on disk. Delete this block once no checkout predates the move.
  if [ -d "$US3_VCPKG_ROOT/installed/vcpkg" ]; then
    echo "Removing legacy vcpkg bookkeeping (will be regenerated)..."
    rm -rf "$US3_VCPKG_ROOT/installed/vcpkg"
  fi

  _triplet=$(_derive_triplet)
  if [ -d "$US3_VCPKG_ROOT/installed/$_triplet" ]; then
    echo "Removing legacy vcpkg installed packages for triplet: $_triplet"
    rm -rf "$US3_VCPKG_ROOT/installed/$_triplet"
  fi
}

_purge_binary_cache() {
  local cache_dir="${US3_VCPKG_CACHE:-$HOME/.vcpkg-cache}"
  if [ -d "$cache_dir" ]; then
    echo "Purging vcpkg binary cache: $cache_dir"
    rm -rf "$cache_dir"
    mkdir -p "$cache_dir"
  else
    echo "Binary cache does not exist: $cache_dir"
  fi
}

if [ "$REBUILD" = true ] && [ "$CLEAN" = false ]; then
  echo "=========================================="
  echo "Tier 1 rebuild: removing build directory"
  echo "=========================================="
  _remove_build_dir keep-deps
  echo "Rebuild clean complete."
  echo ""
fi

if [ "$CLEAN" = true ]; then
  echo "=========================================="
  echo "Tier 2 clean: build dir + vcpkg installed/"
  echo "=========================================="
  _remove_build_dir
  _remove_vcpkg_triplet

  if [ "$PURGE_CACHE" = true ]; then
    echo "------------------------------------------"
    echo "Tier 3: purging binary cache"
    echo "------------------------------------------"
    _purge_binary_cache
  fi

  echo "Clean complete."
  echo ""
fi

echo "=========================================="
echo "UltraScan3 Bootstrap Steps"
echo "=========================================="
echo "  1. Ensure platform toolchain is ready"
echo "  2. Build Qt, Qwt, and other dependencies via vcpkg"
echo "  3. Configure and build UltraScan3"
echo "     Configure preset : $CONFIGURE_PRESET"
echo "     Build preset     : $BUILD_PRESET"
echo ""

# =============================================================================
# SPHINX CHECK - ensure sphinx-build is on PATH and requirements are installed
# =============================================================================
SPHINX_REQUIREMENTS="${SOURCE_DIR}/doc/manual/source/requirements.txt"

# On macOS, pip installs user binaries to a Python-version-specific path
# that isn't on the default PATH. Search for it and add it if found.
if [ "$PLATFORM" = "macOS" ]; then
  if ! command -v sphinx-build &>/dev/null; then
    for pyver in 3.13 3.12 3.11 3.10 3.9 3.8; do
      candidate="$HOME/Library/Python/${pyver}/bin"
      if [ -x "${candidate}/sphinx-build" ]; then
        export PATH="${candidate}:$PATH"
        echo "Found sphinx-build in ${candidate}, added to PATH"
        break
      fi
    done
  fi
fi

# Detect whether pip supports --break-system-packages (pip >= 23.0, Ubuntu 23.04+).
# RHEL/Fedora don't use the PEP 668 externally-managed marker so the flag is
# not needed there and older pip versions will error on it.
_pip_break_flag=""
if python3 -m pip --version &>/dev/null; then
  if python3 -m pip install --break-system-packages --dry-run pip &>/dev/null 2>&1; then
    _pip_break_flag="--break-system-packages"
  fi
fi

# Helper: run pip install with the right flags for this system.
# In CI, actions/setup-python provides a managed venv where --user is not
# only unnecessary but actively rejected. Outside CI, --user installs to
# ~/.local which keeps the system Python clean.
_pip_install() {
  if python3 -m pip --version &>/dev/null; then
    if [ "${CI:-false}" = "true" ]; then
      python3 -m pip install ${_pip_break_flag:+$_pip_break_flag} -q "$@" 2>/dev/null || true
    else
      python3 -m pip install ${_pip_break_flag:+$_pip_break_flag} --user -q "$@" 2>/dev/null || true
    fi
  fi
}

# After a pip --user install, binaries land in ~/.local/bin (Linux) or
# ~/Library/Python/X.Y/bin (macOS). Ensure those are on PATH so
# sphinx-build is findable in non-interactive CI environments.
_add_user_bin_to_path() {
  if [ "$PLATFORM" = "Linux" ] && [ -d "$HOME/.local/bin" ]; then
    case ":$PATH:" in
      *":$HOME/.local/bin:"*) ;;
      *) export PATH="$HOME/.local/bin:$PATH" ;;
    esac
  elif [ "$PLATFORM" = "macOS" ]; then
    for pyver in 3.13 3.12 3.11 3.10 3.9 3.8; do
      candidate="$HOME/Library/Python/${pyver}/bin"
      if [ -d "$candidate" ]; then
        case ":$PATH:" in
          *":${candidate}:"*) ;;
          *) export PATH="${candidate}:$PATH" ;;
        esac
      fi
    done
  fi
}

# Add user bin dirs to PATH now, before any sphinx check, so that a
# previously installed sphinx-build is found in CI without .bash_profile.
_add_user_bin_to_path

# An earlier build.sh could leave a sphinx-build whose shebang names a deleted
# temporary python3 shim. pip treats it as installed, so reinstall Sphinx to
# rewrite the script. A single-target build (--target) builds no documentation,
# so it installs nothing for it.
if [ -z "$BUILD_TARGET" ] && command -v sphinx-build &>/dev/null && ! sphinx-build --version &>/dev/null; then
  echo "sphinx-build at $(command -v sphinx-build) does not run - reinstalling Sphinx..."
  _pip_install --force-reinstall --no-deps -r "$SPHINX_REQUIREMENTS"
fi

if [ -z "$BUILD_TARGET" ] && ! command -v sphinx-build &>/dev/null; then
  echo "sphinx-build not found - attempting to install from requirements.txt..."
  if [ -f "$SPHINX_REQUIREMENTS" ] && python3 -m pip --version &>/dev/null; then
    _pip_install -r "$SPHINX_REQUIREMENTS"
    _add_user_bin_to_path
    if command -v sphinx-build &>/dev/null; then
      echo "sphinx-build installed successfully."
    else
      echo "WARNING: sphinx-build still not found after install - documentation will not be built."
      echo "  Install manually: pip3 install -r doc/manual/source/requirements.txt"
    fi
  else
    echo "WARNING: pip3 or requirements.txt not found - documentation will not be built."
    echo "  Install manually: pip3 install -r doc/manual/source/requirements.txt"
  fi
else
  # sphinx-build present - silently ensure all requirements are up to date
  if [ -f "$SPHINX_REQUIREMENTS" ]; then
    _pip_install -r "$SPHINX_REQUIREMENTS"
  fi
  echo "sphinx-build is available: $(command -v sphinx-build)"
fi

if [ "$BUILD_PKG" = true ] && [ "$PROFILE" = "APP" ] && ! command -v sphinx-build &>/dev/null; then
  echo "ERROR: APP packages require Sphinx so manual.qch and manual.qhc can be generated."
  exit 1
fi

# =============================================================================
# FINAL BUILD SUMMARY
# =============================================================================
echo ""
echo "=========================================="
echo "Ready to build UltraScan3"
echo "=========================================="
echo "  Platform            : ${PLATFORM} (${ARCH})"
echo "  Preset              : ${CONFIGURE_PRESET}"
echo "  Profile             : ${PROFILE}"
echo "  Qt variant          : ${QT_VERSION_LABEL}"
echo "  Installer           : ${BUILD_PKG}"
echo "  Rebuild             : ${REBUILD}"
echo "  Clean               : ${CLEAN}"
echo "  Purge cache         : ${PURGE_CACHE}"
echo "  vcpkg root          : ${VCPKG_ROOT}"
echo "  vcpkg cache         : ${US3_VCPKG_CACHE}"
echo "  vcpkg downloads     : ${US3_VCPKG_DOWNLOADS}"
echo "  vcpkg install opts  : ${VCPKG_INSTALL_OPTIONS:-<none>}"
echo "  vcpkg build jobs    : ${VCPKG_BUILD_JOBS}"
echo "  Build jobs          : ${BUILD_JOBS}"
echo ""

if [ "$NON_INTERACTIVE" = false ]; then
  if [ "$REBUILD" = true ] && [ "$CLEAN" = false ]; then
    echo "Tier 1 rebuild - UltraScan recompiled, vcpkg packages restored from cache"
  elif [ "$CLEAN" = true ] && [ "$PURGE_CACHE" = false ]; then
    echo "Tier 2 clean - dependencies will be reinstalled (binary cache still warm)"
  elif [ "$CLEAN" = true ] && [ "$PURGE_CACHE" = true ]; then
    echo "Tier 3 clean - full recompile from source (binary cache purged)"
  else
    echo "Incremental build - only changed files will be rebuilt"
  fi
  echo "Grab a coffee if this is your first build!"
fi
echo ""

# =============================================================================
# Qt6 macOS .prl/.pri X11R6 fixup
# vcpkg's Qt6 port bakes /usr/X11R6/lib into .prl and .pri files on macOS.
# This path does not exist and causes qwt link failures.
#
# Called both before and after configure: a fresh build tree has nothing to
# scrub until vcpkg has restored into it, while an existing one must be scrubbed
# before it is built against. Idempotent, and globs every tree.
# =============================================================================
_fix_qt6_x11r6_paths() {
  [ "$PLATFORM" = "macOS" ] || return 0
  [ "$QT_VARIANT" = "qt6" ] || return 0

  local _triplet _static_triplet _needs_fix=false _tree _t _f _pri
  _triplet=$(_derive_triplet)
  _static_triplet="${_triplet%-dynamic}"

  local _prl_dirs=() _pri_files=()
  for _tree in build/*/vcpkg_installed "$US3_VCPKG_ROOT"/installed*; do
    for _t in "${_triplet}" "${_static_triplet}"; do
      [ -d "$_tree/${_t}/lib" ] && _prl_dirs+=("$_tree/${_t}/lib")
      _pri_files+=("$_tree/${_t}/share/Qt6/mkspecs/modules/qt_lib_gui_private.pri")
    done
  done

  if [ ${#_prl_dirs[@]} -gt 0 ]; then
    while IFS= read -r -d '' _f; do
      grep -q 'X11R6' "$_f" 2>/dev/null && _needs_fix=true && break
    done < <(find "${_prl_dirs[@]}" -maxdepth 1 -name '*.prl' -print0 2>/dev/null)
  fi

  if [ "$_needs_fix" = false ]; then
    for _pri in "${_pri_files[@]}"; do
      [ -f "$_pri" ] && grep -q 'X11R6' "$_pri" 2>/dev/null && _needs_fix=true && break
    done
  fi

  [ "$_needs_fix" = true ] || return 0

  echo "Fixing Qt6 .prl/.pri files: removing invalid /usr/X11R6/lib path..."
  if [ ${#_prl_dirs[@]} -gt 0 ]; then
    while IFS= read -r -d '' _f; do
      sed -i '' 's| /usr/X11R6/lib||g; s|;/usr/X11R6/lib||g' "$_f"
    done < <(find "${_prl_dirs[@]}" -maxdepth 1 -name '*.prl' -print0 2>/dev/null)
  fi
  for _pri in "${_pri_files[@]}"; do
    [ -f "$_pri" ] && sed -i '' 's|QMAKE_LIBS_OPENGL = /usr/X11R6/lib|QMAKE_LIBS_OPENGL =|g' "$_pri"
  done
  echo "Qt6 X11R6 fixup complete."
}

_fix_qt6_x11r6_paths

# =============================================================================
# CONFIGURE AND BUILD
# =============================================================================
echo "Configuring..."
# TEST builds use the app presets; vcpkg.json's test feature adds GoogleTest.
FEATURE_ARGS=()
if [ "$PROFILE" = "TEST" ]; then
  FEATURE_ARGS=(-DVCPKG_MANIFEST_FEATURES="${QT_VARIANT}-app;test")
fi
DEBUG_TEXT_ARGS=()
if [ "$DEFAULT_DEBUG_TEXT_SET" = true ]; then
  DEBUG_TEXT_ARGS=(-DUS3_DEFAULT_DEBUG_TEXT="${DEFAULT_DEBUG_TEXT}")
fi
cmake --preset "$CONFIGURE_PRESET" \
  -DUS3_PROFILE="${PROFILE}" \
  -DVCPKG_ROOT="$US3_VCPKG_ROOT" \
  -DVCPKG_INSTALL_OPTIONS="$VCPKG_INSTALL_OPTIONS" \
  ${FEATURE_ARGS[@]+"${FEATURE_ARGS[@]}"} \
  ${DEBUG_TEXT_ARGS[@]+"${DEBUG_TEXT_ARGS[@]}"}

# Read back what the toolchain resolved rather than recomputing its rule.
VCPKG_INSTALLED_DIR="$(sed -n 's|^VCPKG_INSTALLED_DIR:PATH=||p' \
  "build/${CONFIGURE_PRESET}/CMakeCache.txt" 2>/dev/null | head -1)"
export VCPKG_INSTALLED_DIR
echo "vcpkg installed dir : ${VCPKG_INSTALLED_DIR:-<unset>}"

# vcpkg has now restored into the build tree; scrub what it just wrote before
# anything links against it.
_fix_qt6_x11r6_paths

echo ""
echo "Building..."

# On Linux with vcpkg Qt, build-time Qt tools (rcc, qhelpgenerator, lupdate)
# are dynamically linked against vcpkg-built libs (libdouble-conversion, libicuXX,
# etc.) that are NOT on the system LD_LIBRARY_PATH. Export the vcpkg lib dir so
# these tools can find their runtime libraries when CMake invokes them.
if [ "$PLATFORM" = "Linux" ]; then
  _vcpkg_lib_dir="${VCPKG_INSTALLED_DIR}/$(_derive_triplet)/lib"
  if [ -d "$_vcpkg_lib_dir" ]; then
    export LD_LIBRARY_PATH="${_vcpkg_lib_dir}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
  fi
fi

if [ -n "$BUILD_TARGET" ]; then
  cmake --build --preset "$BUILD_PRESET" --parallel "$BUILD_JOBS" --target "$BUILD_TARGET"
else
  cmake --build --preset "$BUILD_PRESET" --parallel "$BUILD_JOBS"
fi

echo ""
echo "=========================================="
echo "Build complete!"
echo "=========================================="
echo ""

# =============================================================================
# BUILD SUMMARY
# =============================================================================
BUILD_DIR="build/$CONFIGURE_PRESET"

QT_EXACT_VERSION="unknown"
QWT_EXACT_VERSION="unknown"
OPENSSL_VERSION_DISPLAY="unknown"
MARIADB_VERSION_DISPLAY="unknown"
US3_VERSION_DISPLAY="unknown"

_build_info="$BUILD_DIR/us3_build_info.sh"
if [ -f "$_build_info" ]; then
  # shellcheck disable=SC1090
  source "$_build_info"
  [ -n "${US3_QT_VERSION:-}" ]        && QT_EXACT_VERSION="$US3_QT_VERSION"
  [ -n "${US3_QWT_VERSION:-}" ]       && QWT_EXACT_VERSION="$US3_QWT_VERSION"
  [ -n "${US3_OPENSSL_VERSION:-}" ]   && OPENSSL_VERSION_DISPLAY="$US3_OPENSSL_VERSION"
  [ -n "${US3_MARIADB_VERSION:-}" ]   && MARIADB_VERSION_DISPLAY="$US3_MARIADB_VERSION"
  [ -n "${US3_CMAKE_VERSION:-}" ]     && US3_VERSION_DISPLAY="$US3_CMAKE_VERSION"
fi

if [ "$US3_VERSION_DISPLAY" = "unknown" ]; then
  US3_VERSION_DISPLAY=$(sed -n 's/^.*US_Version[^"]*"\([^"]*\)".*$/\1/p' utils/us_defines.h 2>/dev/null | head -1)
  if [ -z "$US3_VERSION_DISPLAY" ]; then
    US3_VERSION_DISPLAY="unknown"
  fi
fi

BIN_COUNT=0
if [ -d "$BUILD_DIR/bin" ]; then
  BIN_COUNT=$(find "$BUILD_DIR/bin" -maxdepth 1 \( -name '*.app' -o \( -type f -perm -111 \) \) 2>/dev/null | wc -l | tr -d ' ' || echo 0)
fi

echo "=========================================="
echo "Build Summary"
echo "=========================================="
echo "  UltraScan3 version : ${US3_VERSION_DISPLAY}"
echo "  Platform           : ${PLATFORM} (${ARCH})"
echo "  Profile            : ${PROFILE}"
echo "  Configure preset   : ${CONFIGURE_PRESET}"
echo "  Qt                 : ${QT_EXACT_VERSION} (${QT_VERSION_LABEL})"
echo "  Qwt                : ${QWT_EXACT_VERSION}"
echo "  Build directory    : ${BUILD_DIR}"
echo "  Binaries           : ${BIN_COUNT} in ${BUILD_DIR}/bin/"
echo "=========================================="
echo ""
if [ "$NON_INTERACTIVE" = false ]; then
  echo "Next time you build it will be much faster since dependencies are cached."
  echo ""
  echo "To wipe build dir only:  $0 --rebuild"
  echo "To reinstall vcpkg deps: $0 --clean"
  echo "To recompile everything: $0 --clean --purge-cache"
  echo ""
fi

# =============================================================================
# LINUX PACKAGE (--pkg on Linux)
#
#   APP profile -> package_linux_tarball   (desktop, includes GUI, help, etc.)
#   HPC profile -> package_linux_hpc_tarball (headless, no docs, no GUI)
#
# Output (real xz-compressed .tar.xz archives):
#   APP: build/<preset>/UltraScan3-<version>-Linux-<arch>.tar.xz
#   HPC: build/<preset>/UltraScan3-HPC-<version>-Linux-<arch>.tar.xz
# =============================================================================
if [ "$BUILD_PKG" = true ] && [ "$PLATFORM" = "Linux" ]; then
  BUILD_DIR="build/$CONFIGURE_PRESET"

  if [ ! -d "$BUILD_DIR" ]; then
    echo "ERROR: Build directory not found: $BUILD_DIR"
    exit 1
  fi

  if [ "$PROFILE" = "HPC" ]; then
    _PKG_TARGET="package_linux_hpc_tarball"
    _PKG_LABEL="Linux HPC tarball"
    _PKG_STAGE="_hpc_stage/UltraScan3-HPC"
    _DEPLOY_TARGET="deploy_linux_hpc"
  else
    _PKG_TARGET="package_linux_tarball"
    _PKG_LABEL="Linux tarball"
    _PKG_STAGE="_stage/UltraScan3"
    _DEPLOY_TARGET="deploy_linux"
  fi

  echo ""
  echo "=========================================="
  echo "Building ${_PKG_LABEL}..."
  echo "=========================================="
  echo "  CMake target : ${_PKG_TARGET}"
  echo "  Build dir    : ${BUILD_DIR}"
  echo ""

  if ! cmake --build --preset "$BUILD_PRESET" \
             --target "${_PKG_TARGET}" \
             --parallel "$BUILD_JOBS"; then
    echo ""
    echo "ERROR: '${_PKG_TARGET}' target failed."
    echo ""
    echo "Common causes:"
    echo "  1. ${_DEPLOY_TARGET} failed (BIN_DIR empty or deploy script error)."
    echo "     Run: cmake --build --preset $BUILD_PRESET --target ${_DEPLOY_TARGET}"
    echo "  2. tar failed (check that ${_PKG_STAGE} was created)."
    echo ""
    exit 1
  fi

  echo ""
  echo "=========================================="
  echo "${_PKG_LABEL} complete!"
  echo "=========================================="
  echo ""

  bash scripts/report-package.sh "$BUILD_DIR/package-path.txt"
  echo ""
fi

# =============================================================================
# macOS PKG INSTALLER (--pkg on macOS)
# Runs the package_macos_pkg CMake target which:
#   1. Calls deploy_macos to stage the app tree via macdeployqt
#   2. Builds pkgroot with the staged app + LaunchDaemon plist
#   3. Runs pkgbuild to create the component package
#   4. Runs productbuild to create the final installer with UI screens
# Output: build/<preset>/UltraScan3-<version>-macOS.pkg
# =============================================================================
if [ "$BUILD_PKG" = true ] && [ "$PLATFORM" = "macOS" ]; then
  BUILD_DIR="build/$CONFIGURE_PRESET"

  if [ ! -d "$BUILD_DIR" ]; then
    echo "ERROR: Build directory not found: $BUILD_DIR"
    exit 1
  fi

  if [ "$PROFILE" = "HPC" ]; then
    # ------------------------------------------------------------------
    # macOS HPC: produce a portable tar.gz (no PKG installer, no GUI)
    # ------------------------------------------------------------------
    _MAC_PKG_TARGET="package_macos_hpc_tarball"
    _MAC_PKG_LABEL="macOS HPC tarball"
    _MAC_DEPLOY_TARGET="deploy_macos_hpc"

    echo ""
    echo "=========================================="
    echo "Building ${_MAC_PKG_LABEL}..."
    echo "=========================================="
    echo "  CMake target : ${_MAC_PKG_TARGET}"
    echo "  Build dir    : ${BUILD_DIR}"
    echo ""

    if ! cmake --build --preset "$BUILD_PRESET" \
               --target "${_MAC_PKG_TARGET}" \
               --parallel "$BUILD_JOBS"; then
      echo ""
      echo "ERROR: '${_MAC_PKG_TARGET}' target failed."
      echo ""
      echo "Common causes:"
      echo "  1. ${_MAC_DEPLOY_TARGET} failed (macdeployqt not found or no us_* targets built)."
      echo "     Run: cmake --build --preset $BUILD_PRESET --target ${_MAC_DEPLOY_TARGET}"
      echo "  2. tar failed (check that _hpc_stage/UltraScan3-HPC was created)."
      echo ""
      exit 1
    fi

    echo ""
    echo "=========================================="
    echo "${_MAC_PKG_LABEL} complete!"
    echo "=========================================="
    echo ""

    bash scripts/report-package.sh "$BUILD_DIR/package-path.txt"
    echo ""

  else
    # ------------------------------------------------------------------
    # macOS APP: produce the PKG installer (pkgbuild + productbuild)
    # ------------------------------------------------------------------
    echo ""
    echo "=========================================="
    echo "Building macOS PKG installer..."
    echo "=========================================="
    echo "  CMake target : package_macos_pkg"
    echo "  Build dir    : ${BUILD_DIR}"
    echo ""

    if ! cmake --build --preset "$BUILD_PRESET" \
               --target package_macos_pkg \
               --parallel "$BUILD_JOBS"; then
      echo ""
      echo "ERROR: 'package_macos_pkg' target failed."
      echo ""
      echo "Common causes:"
      echo "  1. deploy_macos failed (macdeployqt not found or 'us' target missing)."
      echo "     Run: cmake --build --preset $BUILD_PRESET --target deploy_macos"
      echo "  2. pkgbuild or productbuild returned an error."
      echo "  3. pkg/macos/resources/Welcome.txt or LICENSE.txt is missing."
      echo ""
      exit 1
    fi

    echo ""
    echo "=========================================="
    echo "macOS PKG installer complete!"
    echo "=========================================="
    echo ""

    bash scripts/report-package.sh "$BUILD_DIR/package-path.txt"
    echo ""
    echo "To install (requires admin password):"
    echo "  sudo installer -pkg <path>.pkg -target /"
    echo ""
    echo "To verify after install:"
    echo "  sudo launchctl list | grep ultrascan_sysctl"
    echo "  sysctl kern.sysv.shmmax kern.sysv.shmall"
    echo ""
  fi
fi
