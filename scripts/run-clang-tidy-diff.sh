#!/usr/bin/env bash
# Runs clang-tidy (config: .clang-tidy) on the CHANGED LINES since <base-ref> only.
#
# usage: scripts/run-clang-tidy-diff.sh [--fix] <base-ref> [compile-db-dir ...]
#   --fix   apply the auto-fixable style fixes to the worktree (modernize-*)
#
# Output: tidy.log (raw), tidy-summary.json, tidy.security.count, and GitHub annotations
# on stdout (security findings first as errors, style findings as warnings).
# Exit code 2 on missing clang-tidy binary / invalid compile DB; exit code 1 if there are
# security findings and TIDY_SECURITY_BLOCKING=true; otherwise 0.
set -uo pipefail

fix=()
[ "${1:-}" = "--fix" ] && { fix=(--fix); shift; }
base=${1:?usage: $0 [--fix] <base-ref> [compile-db-dir ...]}
shift
if [ $# -gt 0 ]; then
  dbs=("$@")
else
  dbs=(.)
fi

cd "$(git rev-parse --show-toplevel)" || exit 2
for db in "${dbs[@]}"; do
  [ -f "$db/compile_commands.json" ] || { echo "error: $db/compile_commands.json not found" >&2; exit 2; }
done

rc=0
python3 scripts/clang-tidy-changed.py ${fix[@]+"${fix[@]}"} "$base" "${dbs[@]}" > tidy.log 2>&1 || rc=$?
if [ "$rc" -eq 2 ]; then
  cat tidy.log >&2
  exit 2
fi

python3 - "$PWD" <<'PY'
import json
import os
import re
import sys

root = sys.argv[1].rstrip("/") + "/"
root_real = os.path.realpath(sys.argv[1]).rstrip("/") + "/"
pat = re.compile(r"^(?P<file>/?[^\s:]+):(?P<line>\d+):(?P<col>\d+): (?P<sev>warning|error): (?P<msg>.*) \[(?P<check>[^\]]+)\]$")
seen, sec, style, compile_errors = set(), [], [], []
for raw in open("tidy.log", errors="replace"):
    m = pat.match(raw.rstrip("\n"))
    if not m:
        continue
    f = os.path.normpath(m["file"].replace(root_real, "").replace(root, ""))
    key = (f, m["line"], m["check"])
    if key in seen or not f.startswith(("gui/", "utils/", "programs/", "test/")):
        continue
    seen.add(key)
    chk = m["check"]
    if chk == "clang-diagnostic-error" or (
        m["sev"] == "error" and not chk.startswith(("clang-analyzer-", "bugprone-"))
    ):
        compile_errors.append((f, m["line"], m["col"], chk, m["msg"]))
    elif chk.startswith(("clang-analyzer-", "bugprone-")):
        sec.append((f, m["line"], m["col"], chk, m["msg"]))
    else:
        style.append((f, m["line"], m["col"], chk, m["msg"]))

# compile errors and security findings first
for f, ln, c, chk, msg in compile_errors:
    print("::error file=%s,line=%s,col=%s,title=clang-tidy compile error (%s)::%s" % (f, ln, c, chk, msg))
for f, ln, c, chk, msg in sec:
    print("::error file=%s,line=%s,col=%s,title=clang-tidy %s::%s" % (f, ln, c, chk.split(",")[0], msg))
for f, ln, c, chk, msg in style:
    print("::warning file=%s,line=%s,col=%s,title=clang-tidy %s::%s" % (f, ln, c, chk.split(",")[0], msg))
print(
    "clang-tidy: %d compile error(s), %d security finding(s), %d style finding(s) on changed lines"
    % (len(compile_errors), len(sec), len(style))
)

with open("tidy.security.count", "w", encoding="utf-8") as fh:
    fh.write(str(len(sec)))

summary = {
    "compile_errors": len(compile_errors),
    "security_count": len(sec),
    "style_count": len(style),
    "files_with_issues": len({item[0] for item in sec + style}),
    "security_files_with_issues": len({item[0] for item in sec}),
    "compile_error_findings": [f"{f}:{ln}: [{chk}] {msg}" for f, ln, _c, chk, msg in compile_errors],
    "security_findings": [f"{f}:{ln}: [{chk}] {msg}" for f, ln, _c, chk, msg in sec],
    "style_findings": [f"{f}:{ln}: [{chk}] {msg}" for f, ln, _c, chk, msg in style],
}
with open("tidy-summary.json", "w", encoding="utf-8") as fh:
    json.dump(summary, fh, indent=2)
    fh.write("\n")

if compile_errors:
    sys.stderr.write(f"error: clang-tidy encountered {len(compile_errors)} fatal compile error(s)\n")
    sys.exit(2)
PY
rc=$?
[ "$rc" -ne 0 ] && exit "$rc"

[ "${TIDY_SECURITY_BLOCKING:-false}" = true ] && [ "$(cat tidy.security.count)" != 0 ] && exit 1
exit 0
