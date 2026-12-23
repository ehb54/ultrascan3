#!/usr/bin/env bash
# Takes the pictures of UltraScan windows that the GUI tests and the manual share.
#
# usage: scripts/screenshots.sh update|check <build-dir> [ctest options]
#   update   take every picture and make them the approved ones. Look at the changes before committing.
#   check    take every picture and fail if one differs from its approved picture
#
# The approved pictures are in doc/manual/source/_static/images/screens, where manual pages use them.
# Take all of them on one Linux system before a release, since fonts differ. See test/README.
set -euo pipefail
usage() { sed -n '2,10p' "$0"; exit 2; }
[ $# -ge 2 ] || usage
mode=$1
build=$2
shift 2
case "$mode" in update|check) ;; *) usage ;; esac
[ -f "$build/CTestTestfile.cmake" ] || { echo "error: $build is not a configured build with tests" >&2; exit 2; }

root=$(cd "$(dirname "$0")/.." && pwd)
approved=$root/doc/manual/source/_static/images/screens
output=$(cd "$build" && pwd)/screenshots
rm -rf "$output"
mkdir -p "$output"
export US3_SCREENSHOT_DIR=$output
unset US3_SCREENSHOT_APPROVED
[ "$mode" = update ] || export US3_SCREENSHOT_APPROVED=$approved

rc=0
ctest --test-dir "$build" -L screenshot --no-tests=error --output-on-failure "$@" || rc=$?
count=$(find "$output" -name '*.png' | wc -l | tr -d ' ')
if [ "$rc" != 0 ]; then
   echo "New pictures: $output"
   echo "Approved pictures: $approved"
   exit "$rc"
fi
if [ "$mode" = update ]; then
   mkdir -p "$approved"
   cp "$output"/*.png "$approved"/
   echo "$count picture(s) updated in $approved. Look at them with git diff before committing."
else
   echo "$count picture(s) match the approved ones."
fi
