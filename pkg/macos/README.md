# pkg/macos — macOS PKG Installer Assets

Static assets consumed by `admin/cmake/packaging/macos/MacOsPkg.cmake`
and `admin/cmake/packaging/macos/MacDeploy.cmake`
when building the macOS PKG installer.

## Contents

| Path | Purpose |
|------|---------|
| `distribution.xml.in` | productbuild distribution definition; `@US3_VERSION_STRING@` is substituted by CMake at configure time |
| `component.plist` | pkgbuild component plist; declares relocatability and upgrade behaviour for `us.app` and `Assistant.app` |
| `preinstall` | Retires the legacy UltraScan shared-memory job on upgrade |
| `uninstall.sh` | Staged into `/Applications/UltraScan3/`; provides a supported removal path for end users |
| `launcher/UltraScan3.app` | Dock launcher app bundle template; staged at the root of the install by `MacDeploy.cmake` so users can drag it to the Dock. Contains a shell script that opens `bin/us.app`. |
| `resources/Welcome.txt.in` | Installer welcome screen text; version-stamped by CMake |
| `resources/background.png` | Installer background image shown by the macOS Installer UI |

## Relationship to CMake packaging

Build logic lives entirely in `admin/cmake/packaging/macos/`.
This directory contains only static source assets — no CMake code.

`MacOsPkg.cmake` references these files as `${CMAKE_SOURCE_DIR}/pkg/macos/...`
and stages them into the build tree under `${CMAKE_BINARY_DIR}/pkg/macos/`
before invoking `pkgbuild` and `productbuild`.

`MacDeploy.cmake` additionally copies `launcher/UltraScan3.app` into the
root of the staging directory (`_stage/UltraScan3/`) so the launcher is
included in the final PKG payload at `/Applications/UltraScan3/UltraScan3.app`.

Do not move or rename files here without updating `MacOsPkg.cmake` and `MacDeploy.cmake`.

## Upgrading older installations

UltraScan's programs no longer keep a shared-memory record, so the installer
leaves the system's shared-memory limits as they are. It no longer installs a
boot job or writes kernel settings. On upgrade, it unloads the old
`system/ultrascan_sysctl` job if registered and removes
`/Library/LaunchDaemons/ultrascan_sysctl.plist` if present. This also handles
a plist left behind by an unloaded job.

Values applied earlier in the current boot remain in effect until the system
changes them. On reboot, macOS and the administrator's startup configuration
determine the limits. Neither installation nor removal resets them.

Keep the PKG for upgrades. Copying the application directory alone skips
legacy job cleanup and package receipt tracking.

To check the current limits before or after a restart, run

```sh
sysctl kern.sysv.shmmax kern.sysv.shmmin kern.sysv.shmmni kern.sysv.shmseg kern.sysv.shmall
```

The previous installer did not save the original settings. Restart at your
convenience to clear its temporary changes. Avoid writing hard-coded defaults
because they could override local policy.

## Installer regression test

Run `bash test/packaging/macos-pkg.sh` on macOS to build and expand a small
fixture package with the production packaging target. The macOS installer
workflow also runs the install phase on an ephemeral GitHub-hosted Mac.
It checks a fresh installation, a legacy plist with the job unloaded and
loaded, and a repeated installation. The test job runs `true` instead of
modifying system limits.
