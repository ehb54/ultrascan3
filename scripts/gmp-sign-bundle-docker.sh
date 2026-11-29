#!/usr/bin/env bash
# Build us_gmp_sign's native bundle for the LIMS GMP Reports plugin in the
# pinned Oracle Linux 8 toolchain container, then check it on a clean
# Oracle Linux 10 container, as .github/workflows/gmp-sign-bundle.yml does.
#
#   scripts/gmp-sign-bundle-docker.sh [OUT_DIR]      (default: build/gmp-sign-bundle-docker)
#
# It downloads nothing.  It needs docker and rsync, both images already pulled
# (the toolchain image named in buildsys/toolchain.lock.json and
# oraclelinux:10), and the two build tools vcpkg uses, which you download once
# into OUT_DIR/vcpkg-downloads; it prints the commands when they are missing.
# Both containers run without a network.  Packages come only from the image's
# binary cache, so a package missing from it fails the build at once.
#
# Output: OUT_DIR/us_gmp_sign-native-linux-x86_64-<version>.tar.gz and .sha256,
# and the bundle unpacked at OUT_DIR/native.  Exit 0 means it built and passed
# every check.
set -euo pipefail

repo=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$repo/build/gmp-sign-bundle-docker}
mkdir -p "$out"
out=$(cd "$out" && pwd)

image=$(python3 - "$repo/buildsys/toolchain.lock.json" <<'PY'
import json, sys
pin = json.load(open(sys.argv[1]))["targets"]["oraclelinux8-x64"]
print(f"{pin['image']}@{pin['digest']}")
PY
)

echo "== toolchain image: $image"
for i in "$image" oraclelinux:10; do
  docker image inspect "$i" >/dev/null 2>&1 || { echo "missing image $i: pull it first (docker pull --platform linux/amd64 $i)"; exit 1; }
done

# The tools vcpkg uses, as scripts/vcpkg-tools.json in the image names them.
# The image's package cache was built with exactly these, so no others will do.
downloads="$out/vcpkg-downloads"
mkdir -p "$downloads"
# vcpkg unpacks each archive into tools/<dir> and deletes it, so either form will do.
tools=(
  "cmake-3.31.10-linux-x86_64.tar.gz cmake-3.31.10-linux https://github.com/Kitware/CMake/releases/download/v3.31.10/cmake-3.31.10-linux-x86_64.tar.gz 2555ae413b19a2acfc8d3c4520f0ecc87811ac1e121bec718b679006d03083dfe7218a68e0af0263a80bd8fbb2d23b5975f4533638b71ef9ad62272640f62356"
  "ninja-linux-1.13.2.zip ninja-1.13.2-linux https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-linux.zip 714b900cf10b7ecb1b641c91f4ef696250c64984e5955a8088e4a538d6e8077f43e55f6da47efcedbe316c68d51a9e98feff51734eb0eac1b17aa85af5698753"
)
missing=0
for t in "${tools[@]}"; do
  read -r file unpacked url sha512 <<<"$t"
  if [ -d "$downloads/tools/$unpacked" ] && [ ! -f "$downloads/$file" ]; then
    continue
  elif [ ! -f "$downloads/$file" ]; then
    echo "missing $downloads/$file -- download it with:"
    echo "  curl -fL -o '$downloads/$file' '$url'"
    missing=1
  elif [ "$(shasum -a 512 "$downloads/$file" | cut -d' ' -f1)" != "$sha512" ]; then
    echo "$downloads/$file does not match its SHA-512; delete it and download it again:"
    echo "  curl -fL -o '$downloads/$file' '$url'"
    missing=1
  fi
done
[ "$missing" = 0 ] || exit 1

# The build writes build/ inside the tree it is given, so it gets a copy:
# tracked files and new files that are not ignored, as they are now.
echo "== copying the source tree"
mkdir -p "$out/src"
(cd "$repo" && git ls-files -co --exclude-standard -z) | rsync -a --from0 --files-from=- "$repo"/ "$out/src"/

echo "== building on Oracle Linux 8 (this takes a while under emulation)"
if ! docker run --rm --network none --platform linux/amd64 \
       -v "$out/src":/src -w /src \
       -v "$downloads":/opt/us3-toolchain/downloads \
       -e US3_BUILD_JOBS="${US3_BUILD_JOBS:-4}" \
       -e US3_REQUIRE_BINARY_CACHE=true \
       "$image" bash scripts/build.sh APP --qt6 --target us_gmp_sign_bundle 2>&1 | tee "$out/build.log"; then
  echo "BUILD FAILED; see $out/build.log"
  exit 1
fi

tarball=$(ls "$out"/src/build/*/gmp-sign-bundle/us_gmp_sign-native-linux-x86_64-*.tar.gz)
cp "$tarball" "$tarball.sha256" "$out"/
name=$(basename "$tarball")
echo "== built $name"

echo "== checking on a clean Oracle Linux 10"
docker run --rm --platform linux/amd64 --network none -v "$out":/out:ro oraclelinux:10 bash -euo pipefail -c '
  if rpm -qa | grep -iE "^(qt[0-9]|fontconfig|mariadb|dejavu)"; then echo "not a clean image"; exit 1; fi
  cd /tmp && cp /out/'"$name"' /out/'"$name"'.sha256 . && sha256sum -c '"$name"'.sha256
  tar xzf '"$name"'
  prog=/tmp/native/linux-x86_64/bin/us_gmp_sign
  home=$(mktemp -d); work=$(mktemp -d)
  run() { env -i PATH=/usr/bin:/bin LANG=C.UTF-8 QT_QPA_PLATFORM=offscreen HOME="$home" "$@"; }
  echo "-- --version";   run "$prog" --version
  echo "-- --self-test"; run "$prog" --self-test
  echo "-- a malformed request"
  set +e
  echo "{}" | run "$prog" sign --host 127.0.0.1:1 --database none --user none \
    --investigator-guid 00000000-0000-4000-8000-000000000900 --work-dir "$work"
  code=$?
  set -e
  [ "$code" = 5 ] || { echo "expected exit 5, got $code"; exit 1; }
  [ -z "$(ls -A "$work")" ] || { echo "left files in the work directory"; ls -laR "$work"; exit 1; }
  # Rosetta, which runs x86_64 containers on Apple silicon, caches under HOME.
  left=$(cd "$home" && find . -mindepth 1 ! -path "./.cache" ! -path "./.cache/rosetta*")
  [ -z "$left" ] || { echo "left files under HOME: $left"; exit 1; }
  echo "-- all checks passed"
'
rm -rf "$out/native" && tar xzf "$out/$name" -C "$out"
echo "== done: $out/$name"
cat "$out/$name.sha256"
