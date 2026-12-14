#Requires -Version 5.1
<#
.SYNOPSIS
    UltraScan3 Windows build script.

.DESCRIPTION
    Configures and builds UltraScan3 using CMake presets and vcpkg.
    Uses the same arguments as build.sh on macOS/Linux.

.PARAMETER rebuild
    Tier 1: Remove the CMake build directory, keeping its vcpkg_installed\
    dependencies. Use when you want a clean UltraScan recompile without touching
    dependencies. Does not repair damaged packages -- vcpkg still records them as
    installed and will not refetch; use -clean for that.

.PARAMETER clean
    Tier 2: Remove build dir + vcpkg buildtrees + installed packages for the
    active triplet. Forces vcpkg to reinstall all dependencies. Required after
    vcpkg.json feature changes (e.g. adding qt5-tools[assistant]).

.PARAMETER purge-cache
    Tier 3 (additive to -clean): also wipes the binary cache, forcing a full
    recompile from source. Use when switching compilers or suspecting cache
    corruption. Has no effect without -clean.

.PARAMETER qt6
    Build with Qt6 + Qwt6.3.0 [default]

.PARAMETER qt5
    Build with Qt5 + Qwt6.3.0

.PARAMETER arch
    Target architecture: x64 (default, auto-detect) or arm64

.PARAMETER profile
    Build profile: APP (default), TEST, HPC

.PARAMETER vcpkg-root
    Path to vcpkg installation. Priority: --vcpkg-root > US3_VCPKG_ROOT env > source-tree vcpkg > $HOME\vcpkg

.PARAMETER pkg
    Build the Windows NSIS installer after compiling

.PARAMETER configuration
    Application configuration: Release (default) or Debug

.PARAMETER help
    Show this help message

.EXAMPLE
    .\build.bat
    Qt6, auto-detect arch, APP profile

.EXAMPLE
    .\build.bat --arch arm64
    Qt6, ARM64, APP profile

.EXAMPLE
    .\build.bat --rebuild
    Wipe build dir only, rebuild UltraScan (vcpkg untouched)

.EXAMPLE
    .\build.bat --clean
    Full dep reinstall (after vcpkg.json feature changes)

.EXAMPLE
    .\build.bat --clean --purge-cache
    Nuke everything, recompile all deps from source

.EXAMPLE
    .\build.bat --vcpkg-root C:\dev\myrepo\vcpkg
    Use a specific vcpkg installation

.EXAMPLE
    .\build.bat --pkg
    Build and produce the Windows NSIS installer

.NOTES
    Run via build.bat from any terminal - no special environment needed:
        scripts\build.bat
        scripts\build.bat --arch arm64
        scripts\build.bat --rebuild
        scripts\build.bat --vcpkg-root C:\dev\vcpkg
        scripts\build.bat --pkg

    VCPKG LOCATION (in order of priority):
        1. --vcpkg-root argument
        2. US3_VCPKG_ROOT environment variable
        3. vcpkg\ directory inside the source tree
        4. $HOME\vcpkg (default)

    ENVIRONMENT VARIABLES:
        US3_BUILD_JOBS      Override number of parallel build jobs
        US3_VCPKG_ROOT      Override vcpkg location (see priority above)
        US3_VCPKG_CACHE     Override binary cache path (default: $HOME\.vcpkg-cache)
        US3_VCPKG_DOWNLOADS Override downloads cache path (default: $HOME\vcpkg-downloads)
#>

param(
    [Parameter(Position = 0)]
    [ValidateSet("APP", "TEST", "HPC")]
    [string]$profile = "APP",

    [ValidateSet("Release", "Debug")]
    [string]$configuration = "Release",

    [switch]${rebuild},
    [switch]${clean},
    [switch]${purge-cache},
    [switch]${pkg},
    [switch]${qt6},
    [switch]$qt5,
    [string]${arch}       = "",
    [string]${vcpkg-root} = "",
    [string]${default-debug-text} = $null,
    [switch]${repair-vcpkg},
    [switch]${help}
)

$DocsBuilt = $true
$DocsStatusMessage = ""
$profile = $profile.ToUpperInvariant()
$RequireHelpFiles = ${pkg} -and $profile -eq "APP"

# =============================================================================
# HELP
# =============================================================================
if (${help}) {
    Write-Host "Usage: build.bat [OPTIONS] [PROFILE]"
    Write-Host ""
    Write-Host "OPTIONS:"
    Write-Host "  --configuration Debug    Use Debug dependencies and the debug CRT (default: Release)"
    Write-Host "  --rebuild                Tier 1: removes the CMake build directory, keeping its"
    Write-Host "                             vcpkg_installed\ dependencies. Fast - vcpkg packages"
    Write-Host "                             untouched. Does not repair damaged packages (vcpkg still"
    Write-Host "                             records them as installed); use --clean for that."
    Write-Host "  --clean                  Tier 2: removes build dir + vcpkg buildtrees + installed"
    Write-Host "                             packages for the active triplet. Forces vcpkg to reinstall"
    Write-Host "                             all dependencies. Required after vcpkg.json feature changes."
    Write-Host "  --clean --purge-cache    Tier 3: same as --clean plus wipes the binary cache"
    Write-Host "                             (~/.vcpkg-cache). Forces full recompile from source."
    Write-Host "                             Use when switching compilers or suspecting cache corruption."
    Write-Host "  --pkg                    Build the Windows NSIS installer"
    Write-Host "  --qt6                    Build with Qt6 + Qwt6.3.0 [default]"
    Write-Host "  --qt5                    Build with Qt5 + Qwt6.3.0"
    Write-Host "  --arch x64               Target x64 architecture [default: auto-detect]"
    Write-Host "  --arch arm64             Target ARM64 architecture"
    Write-Host "  --vcpkg-root <path>      Path to vcpkg installation"
    Write-Host "  --default-debug-text <list>  Default debug_text entries baked into binaries"
    Write-Host "                           (comma-separated, e.g. SimFloat=on,SimFloatNNLS=on; kept in the"
    Write-Host "                           CMake cache by later configures that omit it; --default-debug-text \"\" clears it)"
    Write-Host "  --repair-vcpkg           Reset and clean an existing vcpkg git repo before use"
    Write-Host "  --help                   Show this help message"
    Write-Host ""
    Write-Host "PROFILE:"
    Write-Host "  APP                      Desktop/user build (GUI + programs + DB) [default]"
    Write-Host "  TEST                     Dev/CI build (programs + tests, prefer static libs)"
    Write-Host "  HPC                      Headless / no DB / no GUI"
    Write-Host ""
    Write-Host "VCPKG LOCATION (in order of priority):"
    Write-Host "  1. --vcpkg-root <path> argument"
    Write-Host "  2. US3_VCPKG_ROOT environment variable"
    Write-Host "  3. vcpkg\ directory inside the source tree"
    Write-Host "  4. `$HOME\vcpkg (default)"
    Write-Host ""
    Write-Host "EXAMPLES:"
    Write-Host "  build.bat                                  # Qt6, auto-detect arch, APP"
    Write-Host "  build.bat --arch arm64                     # Qt6, ARM64, APP"
    Write-Host "  build.bat --qt6 TEST                       # Qt6, TEST profile"
    Write-Host "  build.bat --rebuild                        # Wipe build dir, rebuild UltraScan only"
    Write-Host "  build.bat --clean                          # Full dep reinstall (after vcpkg.json changes)"
    Write-Host "  build.bat --clean --purge-cache            # Nuke everything, recompile deps from source"
    Write-Host "  build.bat --clean --arch arm64 TEST        # Clean ARM64 Qt6 TEST build"
    Write-Host "  build.bat --vcpkg-root C:\dev\vcpkg        # Use specific vcpkg"
    Write-Host "  build.bat --vcpkg-root .\vcpkg             # Use source-tree vcpkg"
    Write-Host "  build.bat --repair-vcpkg               # Reset/clean existing vcpkg repo"
    Write-Host "  build.bat --pkg                            # Build + produce NSIS installer"
    Write-Host ""
    Write-Host "ENVIRONMENT VARIABLES:"
    Write-Host "  US3_BUILD_JOBS           Override number of parallel build jobs"
    Write-Host "  US3_VCPKG_ROOT           Override vcpkg location (see priority above)"
    Write-Host "  US3_VCPKG_CACHE          Override binary cache path (default: `$HOME\.vcpkg-cache)"
    Write-Host ""
    Write-Host "  NOTE: Qt5 on Windows ARM64 is not supported."
    Write-Host "        Use Qt5 on x64 or Qt6 on ARM64 instead."
    exit 0
}

# =============================================================================
# RESOLVE QT VERSION
# =============================================================================
$QtSuffix = "-qt6"
if ($qt5.IsPresent) { $QtSuffix = "-qt5" }

$profile = $profile.ToUpperInvariant()

if (@("APP","TEST","HPC") -notcontains $profile) {
    Write-Host "ERROR: --profile must be APP, TEST, or HPC" -ForegroundColor Red
    exit 1
}

# =============================================================================
# ARCHITECTURE
# =============================================================================
$Arch = ${arch}
if (-not $Arch) {
    $CpuArch = (Get-CimInstance Win32_Processor).Architecture
    if ($CpuArch -eq 12) { $Arch = "arm64" } else { $Arch = "x64" }
    Write-Host "Auto-detected architecture: $Arch"
} else {
    if (@("x64","arm64") -notcontains $Arch) {
        Write-Host "ERROR: --arch must be x64 or arm64" -ForegroundColor Red
        exit 1
    }
}

# =============================================================================
# BUILD PRESET
# =============================================================================
function Test-UnsupportedBuildMatrix {
    param(
        [string]$Arch,
        [string]$QtSuffix
    )

    $IsQt5 = ($QtSuffix -like "-qt5*")
    $IsArm64 = ($Arch -eq "arm64")

    if ($IsQt5 -and $IsArm64) {
        Write-Host "ERROR: Qt5 on Windows ARM64 is not supported in this build configuration." -ForegroundColor Red
        Write-Host ""
        Write-Host "Recommended alternatives:" -ForegroundColor Yellow
        Write-Host "  --qt5 --arch x64"
        Write-Host "  --qt6 --arch arm64"
        Write-Host ""
        exit 1
    }
}

$ConfigurationName = $configuration.ToLowerInvariant()
if (${pkg} -and $configuration -eq "Debug") {
    Write-Error "Windows installer packaging requires --configuration Release."
    exit 1
}
if ($Arch -eq "arm64") {
    $Preset = "windows-$ConfigurationName$QtSuffix-arm64"
} else {
    $Preset = "windows-$ConfigurationName$QtSuffix"
}

Test-UnsupportedBuildMatrix `
    -Arch $Arch `
    -QtSuffix $QtSuffix

# =============================================================================
# RESOLVE SOURCE ROOT
# =============================================================================
$ScriptDir  = Split-Path -Parent $MyInvocation.MyCommand.Path
$SourceRoot = (Resolve-Path (Join-Path $ScriptDir "..")).Path
Set-Location $SourceRoot

# =============================================================================
# HELPER FUNCTIONS
# =============================================================================
function Get-BuiltinBaseline {
    param([string]$RepoRoot)

    $vcpkgJson = Join-Path $RepoRoot "vcpkg.json"
    $vcpkgConfig = Join-Path $RepoRoot "vcpkg-configuration.json"

    foreach ($file in @($vcpkgJson, $vcpkgConfig)) {
        if (Test-Path $file) {
            try {
                $json = Get-Content $file -Raw | ConvertFrom-Json
                if ($json.'builtin-baseline') {
                    return [string]$json.'builtin-baseline'
                }
            } catch {
                Write-Host "WARNING: Could not parse $file" -ForegroundColor Yellow
            }
        }
    }

    return $null
}

function Test-VcpkgBaselineAvailable {
    param(
        [string]$VcpkgRoot,
        [string]$Baseline
    )

    if (-not $Baseline) { return $true }
    if (-not (Test-Path $VcpkgRoot)) { return $false }

    Push-Location $VcpkgRoot
    try {
        git cat-file -e "${Baseline}^{commit}" 2>$null
        if ($LASTEXITCODE -ne 0) { return $false }

        git show "${Baseline}:versions/baseline.json" 1>$null 2>$null
        if ($LASTEXITCODE -ne 0) { return $false }

        return $true
    }
    finally {
        Pop-Location
    }
}

function Ensure-VcpkgBaselineAvailable {
    param(
        [string]$RepoRoot,
        [string]$VcpkgRoot
    )

    $baseline = Get-BuiltinBaseline -RepoRoot $RepoRoot
    if (-not $baseline) {
        Write-Host "No builtin-baseline found; skipping baseline validation."
        return
    }

    Write-Host "Project builtin-baseline: $baseline"

    if (Test-VcpkgBaselineAvailable -VcpkgRoot $VcpkgRoot -Baseline $baseline) {
        Write-Host "vcpkg baseline is available locally."
        return
    }

    Write-Host "Baseline not available locally. Fetching vcpkg history..." -ForegroundColor Yellow

    Push-Location $VcpkgRoot
    try {
        git fetch --all --tags --prune
        if ($LASTEXITCODE -ne 0) {
            throw "git fetch failed in $VcpkgRoot"
        }
    }
    finally {
        Pop-Location
    }

    if (Test-VcpkgBaselineAvailable -VcpkgRoot $VcpkgRoot -Baseline $baseline) {
        Write-Host "vcpkg baseline became available after fetch."
        return
    }

    Write-Host ""
    Write-Host "ERROR: The requested builtin-baseline is not available in the local vcpkg repo." -ForegroundColor Red
    Write-Host "  Baseline : $baseline"
    Write-Host "  vcpkg    : $VcpkgRoot"
    Write-Host ""
    Write-Host "This usually means the local vcpkg clone is stale, shallow, or from the wrong history." -ForegroundColor Yellow
    Write-Host "Recommended fix:" -ForegroundColor Yellow
    Write-Host "  1. Delete or rename $VcpkgRoot"
    Write-Host "  2. Re-clone microsoft/vcpkg"
    Write-Host "  3. Re-run the build"
    exit 1
}

function Test-PathLengthRisk {
    param(
        [string]$RepoRoot,
        [string]$VcpkgRoot,
        [string]$BuildDir,
        [string]$QtVariant,
        [string]$Platform
    )

    if ($Platform -ne "Windows") { return }

    $repoLen  = $RepoRoot.Length
    $vcpkgLen = $VcpkgRoot.Length
    $buildLen = $BuildDir.Length

    Write-Host "=========================================="
    Write-Host "Windows path-length preflight"
    Write-Host "=========================================="
    Write-Host "Repo root : $RepoRoot"
    Write-Host "Length    : $repoLen"
    Write-Host "vcpkg root: $VcpkgRoot"
    Write-Host "Length    : $vcpkgLen"
    Write-Host "Build dir : $BuildDir"
    Write-Host "Length    : $buildLen"
    Write-Host ""

    $qt5Build = ($QtVariant -match "qt5")

    if ($qt5Build) {
        if ($repoLen -gt 30 -or $vcpkgLen -gt 15 -or $buildLen -gt 70) {
            throw @"
Windows Qt5 build aborted due to high path-length risk.

Qt5 tools are known to fail under long paths.
Move the repository and vcpkg to short roots such as:

  C:\src\us3
  C:\src\vcpkg

or use subst, for example:

  subst X: $RepoRoot
  subst V: $VcpkgRoot

Then re-run the build from the shortened path.
"@
        }
    }
    else {
        if ($repoLen -gt 80 -or $vcpkgLen -gt 60 -or $buildLen -gt 140) {
            Write-Warning "Windows build path is long and may cause toolchain or packaging failures."
            Write-Warning "Recommended short roots:"
            Write-Warning "  C:\src\us3"
            Write-Warning "  C:\src\vcpkg"
        }
    }
}

# =============================================================================
# BUILD DIRECTORY AND BUILD TYPE
# =============================================================================
$BuildDir  = Join-Path $SourceRoot "build\$Preset"
$BuildType = if ($Preset -match "release") { "Release" } else { "Debug" }

# =============================================================================
# HEADER
# =============================================================================
Write-Host "==========================================" -ForegroundColor Cyan
Write-Host "UltraScan3 Build Setup (Windows)"          -ForegroundColor Cyan
Write-Host "==========================================" -ForegroundColor Cyan
Write-Host "NOTE: First build takes 30-45 minutes."
Write-Host "      Dependencies are cached after that."
Write-Host ""

$NonInteractive = ($env:CI -eq "true")
if ($NonInteractive) { Write-Host "Running in CI environment" -ForegroundColor Yellow }

# GitHub-hosted Windows runners have limited free space on C:. Reclaim unused
# tool stacks and place vcpkg root/downloads/installed state on RUNNER_TEMP
# before bootstrapping or configuring. The binary cache path is deliberately
# left unchanged so the workflow cache action and vcpkg continue to agree.
if ($env:GITHUB_ACTIONS -eq "true") {
    $PrepareWindowsCi = Join-Path $ScriptDir "prepare-windows-ci.ps1"
    if (-not (Test-Path $PrepareWindowsCi)) {
        Write-Host "ERROR: Windows CI preparation script not found: $PrepareWindowsCi" -ForegroundColor Red
        exit 1
    }
    & $PrepareWindowsCi
    Write-Host ""
}

Write-Host "Selected build profile : ${profile}"
$QtLabel = switch ($QtSuffix) {
    "-qt6"        { "Qt6 (Qwt 6.3.0)" }
    "-qt5"        { "Qt5 (Qwt 6.3.0)" }
    default       { $QtSuffix }
}
Write-Host "Selected Qt variant    : $QtLabel"
Write-Host "Architecture           : $Arch"
Write-Host "Preset                 : $Preset"
if (${rebuild} -and -not ${clean}) { Write-Host "Rebuild requested       : --rebuild (build dir only)" -ForegroundColor Yellow }
if (${clean})       { Write-Host "Clean requested         : --clean (build dir + vcpkg installed/ for triplet)" -ForegroundColor Yellow }
if (${purge-cache}) { Write-Host "Purge cache requested   : --purge-cache (binary cache will also be wiped)" -ForegroundColor Yellow }
if (${pkg})         { Write-Host "Installer requested     : --pkg" -ForegroundColor Cyan }
Write-Host ""

# =============================================================================
# BUILD PARALLELISM
# =============================================================================
$Cores = if ($env:NUMBER_OF_PROCESSORS) { [int]$env:NUMBER_OF_PROCESSORS } else { 4 }
if ($env:US3_BUILD_JOBS) {
    # Explicit override always wins
    $BuildJobs = [int]$env:US3_BUILD_JOBS
} elseif ($env:CI -eq "true") {
    # CI runners are dedicated -- use every core
    $BuildJobs = $Cores
} else {
    # Local builds: leave ~10% headroom to keep the machine usable
    $BuildJobs = [Math]::Max(1, [Math]::Floor($Cores * 0.9))
}

Write-Host "Detected $Cores cores; using $BuildJobs parallel build jobs."
Write-Host ""

$env:VCPKG_MAX_CONCURRENCY = "$BuildJobs"

# =============================================================================
# WINDOWS BOOTSTRAP
# Delegates to bootstrap-windows.ps1, which is the single authoritative source
# for winget-level prerequisites (cmake, git, ninja, nasm, python, nsis) and
# Visual Studio presence verification. It is idempotent: exits immediately with
# no side effects when all tools are already installed (typical on repeat runs).
# After bootstrap completes, the NSIS PATH self-heal below ensures makensis is
# on PATH for this session even when NSIS is freshly installed.
# =============================================================================
$BootstrapScript = Join-Path $ScriptDir "bootstrap-windows.ps1"
if (-not (Test-Path $BootstrapScript)) {
    Write-Host "ERROR: bootstrap-windows.ps1 not found at $BootstrapScript" -ForegroundColor Red
    Write-Host "Please ensure scripts\bootstrap-windows.ps1 exists in the repository."
    exit 1
}

& $BootstrapScript
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host ""

# =============================================================================
# NSIS PATH SELF-HEAL
# makensis is often installed but not on the default PATH (NSIS does not add
# itself on all Windows versions). Check standard install locations and add
# whichever one exists to the session PATH so downstream cmake --build can
# find it when invoking the package_windows_nsis target.
# bootstrap-windows.ps1 performs the same check during install; this handles
# the case where NSIS was already installed before bootstrap ran.
# =============================================================================
if (-not (Get-Command makensis -ErrorAction SilentlyContinue)) {
    foreach ($NsisDir in @("C:\Program Files (x86)\NSIS", "C:\Program Files\NSIS")) {
        if (Test-Path (Join-Path $NsisDir "makensis.exe")) {
            Write-Host "Found NSIS at $NsisDir -- adding to PATH for this session." -ForegroundColor Yellow
            $env:PATH = "$NsisDir;$env:PATH"
            break
        }
    }
}

# =============================================================================
# SPHINX CHECK
# bootstrap-windows.ps1 ensures python is installed. Here we attempt to install
# Sphinx via pip if sphinx-build is still absent, matching the behaviour of
# build.sh on Linux/macOS.
# =============================================================================
function Add-PythonScriptsToPath {
    param([string]$PythonCommand)

    $ScriptsDir = & $PythonCommand -c "import sysconfig; print(sysconfig.get_path('scripts'))"
    if ($LASTEXITCODE -eq 0 -and $ScriptsDir) {
        $ScriptsDir = "$ScriptsDir".Trim()
        if ((Test-Path $ScriptsDir) -and -not (($env:PATH -split ';') -contains $ScriptsDir)) {
            $env:PATH = "$ScriptsDir;$env:PATH"
            Write-Host "Added Python scripts directory to PATH: $ScriptsDir"
        }
    }
}

if (-not (Get-Command sphinx-build -ErrorAction SilentlyContinue)) {
    $DocsBuilt = $false
    $SphinxRequirements = Join-Path $SourceRoot "doc\manual\source\requirements.txt"
    if (Test-Path $SphinxRequirements) {
        Write-Host "sphinx-build not found -- attempting pip install from requirements.txt..." -ForegroundColor Yellow
        $PyCmd = if (Get-Command py -ErrorAction SilentlyContinue) { "py" }
                 elseif (Get-Command python -ErrorAction SilentlyContinue) { "python" }
                 else { $null }
        if ($PyCmd) {
            & $PyCmd -m pip install -r $SphinxRequirements
            $PipExitCode = $LASTEXITCODE
            Add-PythonScriptsToPath -PythonCommand $PyCmd
            if ($PipExitCode -ne 0) {
                $DocsStatusMessage = "Documentation not built: pip install failed with exit code $PipExitCode."
                Write-Host "ERROR: $DocsStatusMessage" -ForegroundColor Red
            } elseif (Get-Command sphinx-build -ErrorAction SilentlyContinue) {
                Write-Host "sphinx-build installed successfully." -ForegroundColor Green
                $DocsBuilt = $true
            } else {
                $DocsStatusMessage = "Documentation not built: sphinx-build not found after pip install."
                Write-Host "ERROR: sphinx-build is still unavailable after a successful pip install." -ForegroundColor Red
            }
        } else {
            $DocsStatusMessage = "Documentation not built: Python not found."
            Write-Host "WARNING: Python not found. Install Python then run:" -ForegroundColor Yellow
            Write-Host "  py -m pip install -r doc\manual\source\requirements.txt" -ForegroundColor Yellow
        }
    } else {
        $DocsStatusMessage = "Documentation not built: sphinx-build not found."
    }
    Write-Host ""
} else {
    # sphinx-build present -- silently ensure requirements are up to date
    $SphinxRequirements = Join-Path $SourceRoot "doc\manual\source\requirements.txt"
    if (Test-Path $SphinxRequirements) {
        $PyCmd = if (Get-Command py -ErrorAction SilentlyContinue) { "py" }
                 elseif (Get-Command python -ErrorAction SilentlyContinue) { "python" }
                 else { $null }
        if ($PyCmd) {
            & $PyCmd -m pip install -r $SphinxRequirements
            if ($LASTEXITCODE -ne 0) {
                $DocsBuilt = $false
                $DocsStatusMessage = "Documentation dependencies could not be updated (pip exit code $LASTEXITCODE)."
                Write-Host "ERROR: $DocsStatusMessage" -ForegroundColor Red
            }
        }
    }
    Write-Host "sphinx-build is available: $(Get-Command sphinx-build | Select-Object -ExpandProperty Source)"
    Write-Host ""
}

if ($RequireHelpFiles -and -not $DocsBuilt) {
    Write-Host "ERROR: Windows APP installers require manual.qch and manual.qhc." -ForegroundColor Red
    Write-Host "       Resolve the Sphinx error above; packaging will not continue without application help." -ForegroundColor Red
    exit 1
}

# =============================================================================
# VISUAL STUDIO ENVIRONMENT SETUP
# bootstrap-windows.ps1 already verified VS is present and has the C++ workload.
# Here we activate the compiler environment for the current session via
# vcvarsall.bat so that cmake and the MSVC toolchain are on PATH.
# =============================================================================
Write-Host "Setting up Visual Studio compiler environment ($Arch)..."

$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $VsWhere)) {
    Write-Host "ERROR: vswhere.exe not found. Is Visual Studio installed?" -ForegroundColor Red
    Write-Host "Install Visual Studio 2019 or later with 'Desktop development with C++' workload."
    exit 1
}

$VsPath    = & $VsWhere -latest `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -property installationPath 2>$null
$VsVersion = & $VsWhere -latest `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -property catalog_productDisplayVersion 2>$null

if (-not $VsPath) {
    Write-Host "ERROR: No Visual Studio installation with C++ tools found." -ForegroundColor Red
    exit 1
}

$VcVarsAll = Join-Path $VsPath "VC\Auxiliary\Build\vcvarsall.bat"
if (-not (Test-Path $VcVarsAll)) {
    Write-Host "ERROR: vcvarsall.bat not found. Is 'Desktop development with C++' installed?" -ForegroundColor Red
    exit 1
}

Write-Host "Found Visual Studio $VsVersion"
Write-Host "  at: $VsPath"

$TempFile = [System.IO.Path]::GetTempFileName()
cmd /c "`"$VcVarsAll`" $Arch > nul 2>&1 && set" | Out-File $TempFile -Encoding ASCII
Get-Content $TempFile | ForEach-Object {
    if ($_ -match "^([^=]+)=(.*)$") {
        [System.Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], "Process")
    }
}
Remove-Item $TempFile

Write-Host "Compiler environment ready." -ForegroundColor Green
Write-Host ""

# =============================================================================
# VCPKG SETUP
# Priority: --vcpkg-root arg > US3_VCPKG_ROOT env > source-tree vcpkg > ~/vcpkg
# =============================================================================
$SourceTreeVcpkg = Join-Path $SourceRoot "vcpkg"

if (${vcpkg-root}) {
    $VcpkgRoot = ${vcpkg-root}
    Write-Host "Using vcpkg from --vcpkg-root argument: $VcpkgRoot"
} elseif ($env:US3_VCPKG_ROOT) {
    $VcpkgRoot = $env:US3_VCPKG_ROOT
    Write-Host "Using vcpkg from US3_VCPKG_ROOT environment variable: $VcpkgRoot"
} elseif (Test-Path (Join-Path $SourceTreeVcpkg "bootstrap-vcpkg.bat")) {
    $VcpkgRoot = $SourceTreeVcpkg
    Write-Host "Using vcpkg from source tree: $VcpkgRoot"
} else {
    $VcpkgRoot = Join-Path $HOME "vcpkg"
    Write-Host "Using vcpkg from default location: $VcpkgRoot"
}

Write-Host ""

function Test-VcpkgRoot {
    param([string]$Path)

    if (-not (Test-Path $Path)) { return $false }

    $Required = @(
        "bootstrap-vcpkg.bat",
        "scripts\buildsystems\vcpkg.cmake",
        "ports",
        "triplets"
    )

    foreach ($Item in $Required) {
        if (-not (Test-Path (Join-Path $Path $Item))) {
            return $false
        }
    }

    return $true
}

function Test-VcpkgDownloadsOnlyTree {
    param([string]$Path)

    if (-not (Test-Path $Path)) { return $false }

    $DownloadsPath = Join-Path $Path "downloads"
    if (-not (Test-Path $DownloadsPath)) { return $false }

    $Markers = @(
        "bootstrap-vcpkg.bat",
        "scripts\buildsystems\vcpkg.cmake",
        "ports",
        "triplets",
        ".git"
    )

    foreach ($Marker in $Markers) {
        if (Test-Path (Join-Path $Path $Marker)) {
            return $false
        }
    }

    return $true
}

function Test-VcpkgGitRepo {
    param([string]$Path)

    return (Test-Path (Join-Path $Path ".git"))
}

function Test-VcpkgRepoClean {
    param([string]$VcpkgRoot)

    if (-not (Test-VcpkgGitRepo $VcpkgRoot)) { return $false }

    Push-Location $VcpkgRoot
    try {
        git update-index -q --refresh 2>$null

        git diff --quiet
        if ($LASTEXITCODE -ne 0) { return $false }

        git diff --cached --quiet
        if ($LASTEXITCODE -ne 0) { return $false }

        $Untracked = git ls-files --others --exclude-standard
        if ($LASTEXITCODE -ne 0) { return $false }
        if ($Untracked) { return $false }

        return $true
    }
    finally {
        Pop-Location
    }
}



function Repair-VcpkgRepo {
    param([string]$VcpkgRoot)

    if (-not (Test-VcpkgGitRepo $VcpkgRoot)) {
        Write-Host "ERROR: $VcpkgRoot is not a git repository, cannot repair in place." -ForegroundColor Red
        exit 1
    }

    Write-Host "Repairing vcpkg repo at $VcpkgRoot ..." -ForegroundColor Yellow

    # Preserve a detached manifest-baseline checkout while repairing files.

    Push-Location $VcpkgRoot
    try {
        git fetch --all --tags --prune
        if ($LASTEXITCODE -ne 0) {
            throw "git fetch failed"
        }

        git reset --hard HEAD
        if ($LASTEXITCODE -ne 0) {
            throw "git reset --hard failed"
        }

        git clean -xfd
        if ($LASTEXITCODE -ne 0) {
            throw "git clean -xfd failed"
        }
    }
    catch {
        Write-Host "ERROR: Failed to repair vcpkg repo: $($_.Exception.Message)" -ForegroundColor Red
        exit 1
    }
    finally {
        Pop-Location
    }

    Write-Host "vcpkg repo repair complete." -ForegroundColor Green
}

if (Test-Path $VcpkgRoot) {
    if (Test-VcpkgRoot $VcpkgRoot) {
        Write-Host "Found usable vcpkg root at $VcpkgRoot"

        if (-not (Test-VcpkgRepoClean $VcpkgRoot)) {
            if (${repair-vcpkg}) {
                Write-Warning "$VcpkgRoot has local modifications or untracked files."
                Repair-VcpkgRepo $VcpkgRoot
            } else {
                Write-Host "ERROR: Existing vcpkg repo is not clean." -ForegroundColor Red
                Write-Host "  $VcpkgRoot"
                Write-Host ""
                Write-Host "This can cause mixed-state versioning failures." -ForegroundColor Yellow
                Write-Host "Re-run with --repair-vcpkg to reset and clean this repo automatically," -ForegroundColor Yellow
                Write-Host "or delete/reclone it manually." -ForegroundColor Yellow
                exit 1
            }
        }
    } elseif (Test-VcpkgDownloadsOnlyTree $VcpkgRoot) {
        Write-Warning "$VcpkgRoot contains only a cached downloads subtree. Removing it so vcpkg can be cloned cleanly."
        Remove-Item -Recurse -Force $VcpkgRoot
    } else {
        Write-Warning "$VcpkgRoot exists but is not a usable vcpkg tree. Removing it and cloning a fresh copy."
        Remove-Item -Recurse -Force $VcpkgRoot
    }
}

if (-not (Test-Path $VcpkgRoot)) {
    Write-Host "vcpkg not found at $VcpkgRoot, cloning..."
    git clone https://github.com/microsoft/vcpkg.git $VcpkgRoot
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: Failed to clone vcpkg into $VcpkgRoot" -ForegroundColor Red
        exit $LASTEXITCODE
    }
}

# Pin the ports and vcpkg executable before bootstrapping.
$ManifestPath = Join-Path $SourceRoot 'vcpkg.json'
if (Test-Path $ManifestPath) {
    $VcpkgPin = (Get-Content -Raw $ManifestPath | ConvertFrom-Json).'builtin-baseline'
    $CurrentVcpkg = (git -C $VcpkgRoot rev-parse HEAD 2>$null)
    if ($CurrentVcpkg -ne $VcpkgPin) {
        Write-Host "Pinning vcpkg to $VcpkgPin (was $CurrentVcpkg)"
        git -C $VcpkgRoot cat-file -e "$VcpkgPin^{commit}" 2>$null
        if ($LASTEXITCODE -ne 0) {
            git -C $VcpkgRoot fetch --quiet origin $VcpkgPin 2>$null
            if ($LASTEXITCODE -ne 0) { git -C $VcpkgRoot fetch --quiet origin }
        }
        git -C $VcpkgRoot checkout --quiet --detach $VcpkgPin
        if ($LASTEXITCODE -ne 0) {
            Write-Host "ERROR: could not check out pinned vcpkg commit $VcpkgPin" -ForegroundColor Red
            exit 1
        }
        # The tool must match the checkout it was built from.
        Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $VcpkgRoot 'vcpkg.exe')
    }
} else {
    Write-Warning "vcpkg.json not found; using whatever vcpkg is checked out."
}

if (-not (Test-Path (Join-Path $VcpkgRoot "vcpkg.exe"))) {
    Write-Host "Bootstrapping vcpkg at $VcpkgRoot..."
    Push-Location $VcpkgRoot
    & .\bootstrap-vcpkg.bat -disableMetrics
    $BootstrapExit = $LASTEXITCODE
    Pop-Location
    if ($BootstrapExit -ne 0) {
        Write-Host "ERROR: vcpkg bootstrap failed." -ForegroundColor Red
        exit $BootstrapExit
    }
}

# Binary cache: honour US3_VCPKG_CACHE env var, default to $HOME\.vcpkg-cache
$VcpkgCacheDir = if ($env:US3_VCPKG_CACHE) { $env:US3_VCPKG_CACHE } else { Join-Path $HOME ".vcpkg-cache" }
if (-not (Test-Path $VcpkgCacheDir)) { New-Item -ItemType Directory -Path $VcpkgCacheDir -Force | Out-Null }

# Downloads cache: honour US3_VCPKG_DOWNLOADS env var, default to $HOME\vcpkg-downloads
$VcpkgDownloadsDir = if ($env:US3_VCPKG_DOWNLOADS) { $env:US3_VCPKG_DOWNLOADS } else { Join-Path $HOME "vcpkg-downloads" }
if (-not (Test-Path $VcpkgDownloadsDir)) { New-Item -ItemType Directory -Path $VcpkgDownloadsDir -Force | Out-Null }

$env:VCPKG_ROOT           = $VcpkgRoot
if ($env:VCPKG_BINARY_SOURCES) {
    Write-Host "Using caller-provided vcpkg binary cache sources"
} else {
    $env:VCPKG_BINARY_SOURCES = "clear;files,$VcpkgCacheDir,readwrite"
    Write-Host "Using local vcpkg binary cache: $VcpkgCacheDir"
}
# Cleared, not merely left unset: an inherited value (CI runner, earlier shell)
# would override vcpkg's build-tree default and re-share the tree.
$env:VCPKG_INSTALLED_DIR  = $null
$env:VCPKG_DOWNLOADS      = $VcpkgDownloadsDir

# Options handed to `vcpkg install`, mirroring scripts/build.sh.
#
# ';' rather than a space is required: this is passed through
# -DVCPKG_INSTALL_OPTIONS below and vcpkg.cmake expands it as a CMake *list*,
# so a space-separated value would arrive at vcpkg as one bogus argument.
#
# --clean-after-build keeps peak disk usage down; Windows runners are the
# tightest on space of any target we build.
$VcpkgInstallOptions = "--clean-after-build"

# --only-binarycaching turns a binary-cache miss into a hard failure instead of
# a multi-hour source rebuild. Set by scripts/fetch-toolchain.ps1 for targets
# whose compiler is pinned; see the matching block in scripts/build.sh for why
# it is a per-target policy and not a blanket one.
if ($env:US3_REQUIRE_BINARY_CACHE -eq "true") {
    $VcpkgInstallOptions = "$VcpkgInstallOptions;--only-binarycaching"
    Write-Host "Binary cache enforced: dependencies must come from the pinned toolchain."
}

if (-not (Test-Path (Join-Path $VcpkgRoot "scripts\buildsystems\vcpkg.cmake"))) {
    Write-Host "ERROR: vcpkg toolchain not found." -ForegroundColor Red
    exit 1
}

Write-Host "vcpkg ready." -ForegroundColor Green
Write-Host "  root      : $VcpkgRoot"
Write-Host "  cache     : $VcpkgCacheDir"
Write-Host "  downloads : $VcpkgDownloadsDir"
Write-Host "  install   : $VcpkgInstallOptions"
Write-Host ""

# Ensure the manifest's dependency baseline exists in the local history.
# Do not check out that commit: vcpkg.exe must match the currently checked-out
# scripts and bootstrap files.
Ensure-VcpkgBaselineAvailable -RepoRoot $SourceRoot -VcpkgRoot $VcpkgRoot
Write-Host ""


# =============================================================================
# CLEAN / REBUILD (tiered)
#
#  --rebuild       Tier 1 : build dir only
#  --clean         Tier 2 : build dir + vcpkg buildtrees + installed/ for triplet
#  --purge-cache   Tier 3 : additive to --clean; also wipes binary cache
# =============================================================================

# Derive the vcpkg triplet for this build.
# Must match what the CMake presets pass as VCPKG_TARGET_TRIPLET.
function Get-VcpkgTriplet {
    if ($Arch -eq "arm64") { return "arm64-windows" }
    else                   { return "x64-windows" }
}

# vcpkg installs into build\<preset>\vcpkg_installed, so removing the whole
# build dir would take the dependencies with it. Tier 1 passes -KeepDeps to
# hold to its documented promise that vcpkg packages are untouched; tier 2 does
# not, which is what --clean means.
#
# -LiteralPath so a build path containing [ or ] is not glob-expanded. The $null
# check matters because a second --rebuild finds only vcpkg_installed left, and
# Remove-Item -Force $null would fail binding and be misreported as a lock.
function Remove-BuildDir {
    param([switch]$KeepDeps)

    if (-not (Test-Path $BuildDir)) {
        Write-Host "Build directory does not exist: $BuildDir"
        return
    }

    $DepsDir = Join-Path $BuildDir "vcpkg_installed"
    if ($KeepDeps -and (Test-Path $DepsDir)) {
        $Targets = Get-ChildItem -Force -LiteralPath $BuildDir |
                   Where-Object { $_.Name -ne "vcpkg_installed" }
        Write-Host "Removing build directory (keeping vcpkg_installed): $BuildDir"
    } else {
        $Targets = $null
        Write-Host "Removing build directory: $BuildDir"
    }

    $Remove = {
        if ($null -eq $Targets) {
            Remove-Item -Recurse -Force -LiteralPath $BuildDir -ErrorAction Stop
        } elseif ($Targets) {
            Remove-Item -Recurse -Force -LiteralPath $Targets.FullName -ErrorAction Stop
        }
    }

    try {
        & $Remove
    } catch {
        Write-Warning "Initial removal failed: $($_.Exception.Message)"
        Write-Host "Stopping likely locking processes..."
        Get-Process -ErrorAction SilentlyContinue | Where-Object {
            $_.ProcessName -match '^(assistant|designer|linguist|qtdiag|qtplugininfo|cmake|ctest|us_.*|UltraScan.*)$'
        } | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Seconds 2
        try {
            & $Remove
        } catch {
            Write-Error "Unable to remove build directory: $BuildDir"
            Write-Error "A file is still locked. Close any running UltraScan/Qt processes and retry."
            exit 1
        }
    }
}

# Installed packages live in build\<preset>\vcpkg_installed and go with the
# build dir. The shared buildtrees, and any legacy tree left over from when
# packages did live under VCPKG_ROOT, are what remain to clean here.
function Remove-VcpkgTriplet {
    $VcpkgBuildtrees = Join-Path $VcpkgRoot "buildtrees"
    if (Test-Path $VcpkgBuildtrees) {
        Write-Host "Removing vcpkg buildtrees..."
        try   { Remove-Item -Recurse -Force $VcpkgBuildtrees -ErrorAction Stop }
        catch { Write-Warning "Could not fully remove vcpkg buildtrees: $($_.Exception.Message)" }
    }

    # Legacy shared tree, from before packages moved into the build tree:
    # toolchain.cmake drops the stale cache entry but cannot delete the tree.
    # Bookkeeping goes unconditionally -- stale 'half-installed' entries outlive a
    # triplet dir removed by an earlier clean and make vcpkg fail on pkgconfig
    # files no longer on disk. Delete this block once no checkout predates the move.
    $VcpkgBookkeeping = Join-Path $VcpkgRoot "installed\vcpkg"
    if (Test-Path $VcpkgBookkeeping) {
        Write-Host "Removing legacy vcpkg bookkeeping (will be regenerated)..."
        try   { Remove-Item -Recurse -Force -LiteralPath $VcpkgBookkeeping -ErrorAction Stop }
        catch { Write-Warning "Could not fully remove vcpkg bookkeeping: $($_.Exception.Message)" }
    }

    $TripletDir = Join-Path $VcpkgRoot "installed\$(Get-VcpkgTriplet)"
    if (Test-Path $TripletDir) {
        Write-Host "Removing legacy vcpkg installed packages for triplet: $TripletDir"
        try   { Remove-Item -Recurse -Force -LiteralPath $TripletDir -ErrorAction Stop }
        catch { Write-Warning "Could not fully remove triplet dir: $($_.Exception.Message)" }
    }
}

function Remove-BinaryCache {
    if (Test-Path $VcpkgCacheDir) {
        Write-Host "Purging vcpkg binary cache: $VcpkgCacheDir"
        try   { Remove-Item -Recurse -Force $VcpkgCacheDir -ErrorAction Stop }
        catch { Write-Warning "Could not fully purge binary cache: $($_.Exception.Message)" }
        New-Item -ItemType Directory -Path $VcpkgCacheDir -Force | Out-Null
    } else {
        Write-Host "Binary cache does not exist: $VcpkgCacheDir"
    }
}

if (${rebuild} -and -not ${clean}) {
    Write-Host "==========================================" -ForegroundColor Yellow
    Write-Host "Tier 1 rebuild: removing build directory"  -ForegroundColor Yellow
    Write-Host "==========================================" -ForegroundColor Yellow
    Remove-BuildDir -KeepDeps
    Write-Host "Rebuild clean complete." -ForegroundColor Green
    Write-Host ""
}

if (${clean}) {
    Write-Host "==========================================" -ForegroundColor Yellow
    Write-Host "Tier 2 clean: build dir + vcpkg installed/" -ForegroundColor Yellow
    Write-Host "==========================================" -ForegroundColor Yellow
    Remove-BuildDir
    Remove-VcpkgTriplet

    if (${purge-cache}) {
        Write-Host "------------------------------------------" -ForegroundColor Yellow
        Write-Host "Tier 3: purging binary cache"              -ForegroundColor Yellow
        Write-Host "------------------------------------------" -ForegroundColor Yellow
        Remove-BinaryCache
    }

    Write-Host "Clean complete." -ForegroundColor Green
    Write-Host ""
}

# =============================================================================
# BUILD SUMMARY
# =============================================================================
Write-Host "==========================================" -ForegroundColor Cyan
Write-Host "Ready to build UltraScan3"                 -ForegroundColor Cyan
Write-Host "==========================================" -ForegroundColor Cyan
Write-Host "  Platform      : Windows ($Arch)"
Write-Host "  Preset        : $Preset"
Write-Host "  Profile       : ${profile}"
Write-Host "  Qt variant    : $QtLabel"
Write-Host "  Installer     : $(${pkg}.IsPresent)"
Write-Host "  Rebuild       : $(${rebuild}.IsPresent)"
Write-Host "  Clean         : $(${clean}.IsPresent)"
Write-Host "  Purge cache   : $(${purge-cache}.IsPresent)"
Write-Host "  vcpkg root    : $VcpkgRoot"
Write-Host "  Build jobs    : $BuildJobs"
Write-Host ""
Write-Host "Steps:"
Write-Host "  1. Configure CMake with vcpkg toolchain"
Write-Host "  2. Build dependencies (~10 min first time)"
Write-Host "  3. Build UltraScan3 (~5 min)"
if (${pkg}) {
    Write-Host "  4. Stage Qt DLLs and produce NSIS installer"
}
Write-Host ""
if (-not $NonInteractive) {
    if (${rebuild} -and -not ${clean}) {
        Write-Host "Tier 1 rebuild - UltraScan recompiled, vcpkg packages restored from cache" -ForegroundColor Yellow
    } elseif (${clean} -and -not ${purge-cache}) {
        Write-Host "Tier 2 clean - dependencies will be reinstalled (binary cache still warm)" -ForegroundColor Yellow
    } elseif (${clean} -and ${purge-cache}) {
        Write-Host "Tier 3 clean - full recompile from source (binary cache purged)" -ForegroundColor Yellow
    } else {
        Write-Host "Incremental build - only changed files will be rebuilt"
    }
    Write-Host "Grab a coffee if this is your first build!" -ForegroundColor Yellow
    Write-Host ""
}

Test-PathLengthRisk `
    -RepoRoot $SourceRoot `
    -VcpkgRoot $VcpkgRoot `
    -BuildDir $BuildDir `
    -QtVariant $QtSuffix `
    -Platform "Windows"

# =============================================================================
# CONFIGURE AND BUILD
#
# NOTE: Do NOT pass -DCMAKE_TOOLCHAIN_FILE here.
#   toolchain.cmake (set in windows-base preset) handles triplet detection
#   and includes vcpkg via $env:VCPKG_ROOT which is already exported above.
#
# vcpkg manifest install runs automatically during cmake configure, installing
# all dependencies declared in vcpkg.json for the active feature and triplet.
# =============================================================================
Write-Host "Configuring..." -ForegroundColor Cyan
# TEST builds use the app presets; vcpkg.json's test feature adds GoogleTest.
$FeatureArgs = @()
if ($profile -eq "TEST") {
    $FeatureArgs = @("-DVCPKG_MANIFEST_FEATURES=$($QtSuffix.TrimStart('-'))-app;test")
}
$DebugTextArgs = @()
if ($PSBoundParameters.ContainsKey('default-debug-text')) {
    $DebugTextArgs = @("-DUS3_DEFAULT_DEBUG_TEXT=${default-debug-text}")
} elseif (Test-Path Env:US3_DEFAULT_DEBUG_TEXT) {
    $DebugTextArgs = @("-DUS3_DEFAULT_DEBUG_TEXT=$($env:US3_DEFAULT_DEBUG_TEXT)")
}
cmake --preset $Preset -DUS3_PROFILE="${profile}" -DVCPKG_INSTALL_OPTIONS="$VcpkgInstallOptions" @FeatureArgs @DebugTextArgs
if ($LASTEXITCODE -ne 0) { Write-Host "ERROR: CMake configuration failed." -ForegroundColor Red; exit $LASTEXITCODE }

# Read back what the toolchain resolved rather than recomputing its rule.
# Exported unconditionally, matching build.sh: scoping it to the windeployqt
# check below left it unset for everything downstream on the HPC profile.
$VcpkgInstalledDir = Join-Path $BuildDir "vcpkg_installed"
$CacheMatch = Select-String -Path (Join-Path $BuildDir "CMakeCache.txt") `
    -Pattern '^VCPKG_INSTALLED_DIR:PATH=(.*)$' -ErrorAction SilentlyContinue |
    Select-Object -First 1
if ($CacheMatch) { $VcpkgInstalledDir = $CacheMatch.Matches.Groups[1].Value }
$env:VCPKG_INSTALLED_DIR = $VcpkgInstalledDir
Write-Host "vcpkg installed dir: $VcpkgInstalledDir"

# =============================================================================
# POST-CONFIGURE: verify windeployqt is present for the target triplet.
#
# The vcpkg manifest install ran during cmake configure above.  If windeployqt
# is still missing, vcpkg.json does not include the Qt tools dependency for the
# active feature, or vcpkg placed the tools under the host triplet in a
# cross-compile scenario.  Fail now rather than letting the build produce a
# broken package.
# =============================================================================
if ($profile -ne "HPC") {
    $TargetTriplet = Get-VcpkgTriplet
    if ($QtSuffix -eq "-qt6") {
        $ExpectedTool   = Join-Path $VcpkgInstalledDir "$TargetTriplet\tools\Qt6\bin\windeployqt.exe"
        $QtToolsFeature = "qt6-app (qttools[assistant])"
    } else {
        $ExpectedTool   = Join-Path $VcpkgInstalledDir "$TargetTriplet\tools\qt5-tools\bin\windeployqt.exe"
        $QtToolsFeature = "qt5-app (qt5-tools)"
    }

    if (-not (Test-Path $ExpectedTool)) {
        Write-Host ""
        Write-Host "ERROR: windeployqt.exe not found for $TargetTriplet after cmake configure." -ForegroundColor Red
        Write-Host "  Expected : $ExpectedTool" -ForegroundColor Red
        Write-Host ""
        Write-Host "The vcpkg manifest install ran but did not produce windeployqt.exe" -ForegroundColor Yellow
        Write-Host "for the target triplet $TargetTriplet." -ForegroundColor Yellow
        Write-Host "Verify vcpkg.json includes the Qt tools for feature: $QtToolsFeature" -ForegroundColor Yellow
        Write-Host "Then rerun: scripts\build.bat --arch $Arch$(if (${pkg}) { ' --pkg' })" -ForegroundColor Yellow
        exit 1
    }
}

Write-Host ""
Write-Host "Building..." -ForegroundColor Cyan
# Keep the wrapper full build for its other enabled targets. The APP package
# target also builds its own complete program and documentation dependencies.
cmake --build $BuildDir --config $BuildType --parallel $BuildJobs
if ($LASTEXITCODE -ne 0) { Write-Host "ERROR: Build failed." -ForegroundColor Red; exit $LASTEXITCODE }

if (${pkg}) {
    Write-Host "Building Windows installer..." -ForegroundColor Cyan
    cmake --build $BuildDir --config $BuildType --target package_windows_nsis --parallel $BuildJobs
    if ($LASTEXITCODE -ne 0) { Write-Host "ERROR: Installer build failed." -ForegroundColor Red; exit $LASTEXITCODE }
}

Write-Host ""
Write-Host "==========================================" -ForegroundColor Green
Write-Host "Build complete!"                           -ForegroundColor Green
Write-Host "==========================================" -ForegroundColor Green
Write-Host ""
if (${pkg}) {
    try {
        & "$PSScriptRoot/report-package.ps1" -ReceiptPath (Join-Path $BuildDir "package-path.txt")
    } catch {
        Write-Host "ERROR: Package output reporting failed: $_" -ForegroundColor Red
        exit 1
    }
    Write-Host ""
}
if (-not $NonInteractive) {
    if (-not $DocsBuilt) {
        Write-Host "WARNING: $DocsStatusMessage" -ForegroundColor Yellow
        Write-Host "         Help files (manual.qch/manual.qhc) were not generated." -ForegroundColor Yellow
        Write-Host ""
    }

    Write-Host "Next time you build it will be much faster since dependencies are cached."
    Write-Host ""
    Write-Host "To wipe build dir only:  .\build.bat --rebuild"
    Write-Host "To reinstall vcpkg deps: .\build.bat --clean"
    Write-Host "To recompile everything: .\build.bat --clean --purge-cache"
    if (-not ${pkg}) {
        Write-Host "To build the installer:  .\build.bat --pkg"
    }
    Write-Host ""
}
