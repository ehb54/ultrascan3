#!/bin/bash
# Exercise the production package target with small stand-ins for the two
# bundles listed in component.plist. Only install on disposable hosted Macs.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
build="$work/build"
cp -R pkg "$work/"
cp LICENSE.txt "$work/"
cat > "$work/CMakeLists.txt" <<CMAKE
cmake_minimum_required(VERSION 3.20)
project(InstallerTest VERSION 1.0 LANGUAGES NONE)
add_custom_target(deploy_macos)
include("$PWD/admin/cmake/packaging/macos/MacOsPkg.cmake")
CMAKE
for app in us Assistant; do
    contents="$build/_stage/UltraScan3/bin/$app.app/Contents"
    mkdir -p "$contents/MacOS"
    cp pkg/macos/launcher/UltraScan3.app/Contents/Info.plist "$contents/"
    plutil -replace CFBundleIdentifier -string "org.example.$app" "$contents/Info.plist"
    plutil -replace CFBundleExecutable -string "$app" "$contents/Info.plist"
    plutil -insert CFBundleVersion -string 1 "$contents/Info.plist"
    printf '#!/bin/sh\necho fixture-ok\n' > "$contents/MacOS/$app"
    chmod +x "$contents/MacOS/$app"
done

# Simulate an incremental build following the last installer with a daemon.
staging="$build/pkg/macos"
mkdir -p "$staging/pkgroot/Library/LaunchDaemons" "$staging/scripts"
touch "$staging/pkgroot/Library/LaunchDaemons/ultrascan_sysctl.plist" "$staging/scripts/postinstall"
cmake -S "$work" -B "$build"
cmake --build "$build" --target package_macos_pkg
package=$(cat "$build/package-path.txt")
pkgutil --expand-full "$package" "$work/expanded"
component="$work/expanded/ultrascan3-component.pkg"
test -x "$component/Scripts/preinstall"
test ! -e "$component/Scripts/postinstall"
test ! -e "$component/Payload/Library"
test -x "$component/Payload/Applications/UltraScan3/uninstall.sh"
echo "Package contents verified"
[[ ${1:-} == --install ]] || exit 0
[[ ${RUNNER_ENVIRONMENT:-} == github-hosted && ${RUNNER_OS:-} == macOS ]]

appdir=/Applications/UltraScan3
plist=/Library/LaunchDaemons/ultrascan_sysctl.plist
job=system/ultrascan_sysctl
limits() {
    sysctl kern.sysv.shmmax kern.sysv.shmmin kern.sysv.shmmni kern.sysv.shmseg kern.sysv.shmall
}
absent() {
    local rc=0
    sudo launchctl print "$job" >/dev/null 2>&1 || rc=$?
    test "$rc" = 113
}
test ! -e "$appdir"
test ! -e "$plist"
absent
before=$(limits)
# Model the legacy one-shot job without changing any kernel settings.
cat > "$work/job.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>Label</key><string>ultrascan_sysctl</string>
<key>ProgramArguments</key><array><string>/usr/bin/true</string></array>
<key>RunAtLoad</key><true/>
</dict></plist>
PLIST
for state in fresh unloaded loaded rerun; do
    echo "Testing $state"
    if [[ $state == unloaded || $state == loaded ]]; then
        sudo install -o root -g wheel -m 644 "$work/job.plist" "$plist"
        if [[ $state == loaded ]]; then
            sudo launchctl bootstrap system "$plist"
            sudo launchctl print "$job" >/dev/null
        else
            absent
        fi
    fi
    sudo installer -pkg "$package" -target /
    test ! -e "$plist"
    absent
    test "$(limits)" = "$before"
    test "$("$appdir/bin/us.app/Contents/MacOS/us")" = fixture-ok
    pkgutil --pkg-info com.aucsolutions.ultrascan3
done
