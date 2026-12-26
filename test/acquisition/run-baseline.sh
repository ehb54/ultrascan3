#!/usr/bin/env bash
# Runs the GMP acquisition baseline harness with settings from an environment file.
#   test/acquisition/run-baseline.sh ENV_FILE [OUT_DIR]
set -euo pipefail

env_file=${1:?usage: run-baseline.sh ENV_FILE [OUT_DIR]}
here=$(cd "$(dirname "$0")/../.." && pwd)
bin=${US3_BL_BIN:-$here/build/bin/us_gmp_baseline}

set -a
# shellcheck disable=SC1090
. "$env_file"
set +a

# The live phase follows a whole run; QTest aborts a slot after 300 s by default.
export QTEST_FUNCTION_TIMEOUT=${QTEST_FUNCTION_TIMEOUT:-10800000}
export US3_BL_OUT=${2:-${US3_BL_OUT:-$PWD/gmp-baseline-$(date -u +%Y%m%dT%H%M%SZ)}}
mkdir -p "$US3_BL_OUT"
echo "output: $US3_BL_OUT"

# The harness writes its own record; stdout/stderr keep the desktop's debug output.
"$bin" -maxwarnings 0 -o "$US3_BL_OUT/qtest.txt,txt" -o -,txt > "$US3_BL_OUT/console.log" 2>&1
