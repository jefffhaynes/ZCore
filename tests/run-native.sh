#!/usr/bin/env bash
#
# Builds and runs the tests on native_sim: those named, or every folder beside this
# script that has a CMakeLists.txt.
#
#   tests/run-native.sh [--fetch] [test...]
#
# --fetch only downloads what the tests need.
#
# ZEPHYR_VERSION is the Zephyr tag to test against, or one such as ncs-v3.2.1 for nRF
# Connect SDK's Zephyr. ZEPHYR_SOURCE is a local repository to clone it from, if there is
# one, rather than GitHub. ZCORE_NATIVE_DIR is where clones and builds are kept.

set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
ROOT=${ZCORE_NATIVE_DIR:-/tmp/zcore-native}
ZEPHYR_VERSION=${ZEPHYR_VERSION:-v4.3.0}

if [[ "$ZEPHYR_VERSION" == ncs-* ]]; then
    ZEPHYR=https://github.com/nrfconnect/sdk-zephyr
    ZEPHYR_SOURCE=${ZEPHYR_SOURCE:-}
else
    ZEPHYR=https://github.com/zephyrproject-rtos/zephyr
    ZEPHYR_SOURCE=${ZEPHYR_SOURCE:-/mnt/c/zephyr/zephyr}
fi

if [[ "$ROOT" != /* ]]; then
    echo "ZCORE_NATIVE_DIR must be an absolute Linux path, not $ROOT: run this from PowerShell, not Git Bash" >&2
    exit 1
fi

# Each version has its own clone and Python packages, as what Zephyr requires varies.
WORK=$ROOT/$ZEPHYR_VERSION

mkdir -p "$WORK"

if [ ! -d "$WORK/zephyr" ]; then
    source=$ZEPHYR
    [ -d "$ZEPHYR_SOURCE" ] && source=file://$ZEPHYR_SOURCE
    echo "Cloning Zephyr $ZEPHYR_VERSION from $source"
    git -c core.autocrlf=false -c advice.detachedHead=false \
        clone -q --depth 1 --branch "$ZEPHYR_VERSION" "$source" "$WORK/zephyr"
fi

if [ ! -d "$WORK/py" ]; then
    echo "Installing cmake, ninja and Zephyr's Python deps"
    pip3 install -q --target "$WORK/py" "cmake>=3.20,<4" ninja -r "$WORK/zephyr/scripts/requirements-base.txt"
fi

export PYTHONPATH=$WORK/py PATH=$WORK/py/bin:$PATH ZEPHYR_BASE=$WORK/zephyr ZEPHYR_TOOLCHAIN_VARIANT=host

# What `west init -l zephyr` writes. West itself refuses if a folder above is a workspace already.
if [ ! -f "$WORK/.west/config" ]; then
    mkdir -p "$WORK/.west"
    printf '[manifest]\npath = zephyr\nfile = west.yml\n' > "$WORK/.west/config"
fi

# Mbed TLS keeps its crypto in a module of its own from Zephyr 4.4.
modules=$(cd "$WORK" && west list -f '{name}' | grep -xE 'fatfs|littlefs|mbedtls|tf-psa-crypto')
if ! (cd "$WORK" && west update --narrow -o=--depth=1 $modules) > "$WORK/modules.log" 2>&1; then
    tail -20 "$WORK/modules.log"
    echo "Couldn't fetch Zephyr's modules" >&2
    exit 1
fi

if [ "${1:-}" = --fetch ]; then
    exit
fi

tests=("$@")
if [ ${#tests[@]} -eq 0 ]; then
    for dir in "$REPO"/tests/*/; do
        [ -f "$dir/CMakeLists.txt" ] && tests+=("$(basename "$dir")")
    done
fi

mkdir -p "$WORK/build"
failed=()
for test in "${tests[@]}"; do
    build=$WORK/build/$test
    echo "== $test"

    rm -rf "$build"

    if ! cmake -GNinja -S "$REPO/tests/$test" -B "$build" -DBOARD=native_sim/native/64 \
            -DUSER_CACHE_DIR="$WORK/cache" > "$build.configure.log" 2>&1; then
        tail -40 "$build.configure.log"; failed+=("$test"); continue
    fi

    if ! ninja -C "$build" -k0 > "$build.build.log" 2>&1; then
        { grep -E 'error' -A3 "$build.build.log" || tail -40 "$build.build.log"; } | head -60 || true
        failed+=("$test"); continue
    fi

    # In the build folder, which starts empty, as native_sim keeps its flash in a file in the current one.
    (cd "$build" && zephyr/zephyr.exe -stop_at=120) | tee "$build.run.log" || true
    grep -q "PROJECT EXECUTION SUCCESSFUL" "$build.run.log" || failed+=("$test")
done

if [ ${#failed[@]} -ne 0 ]; then
    echo "FAILED: ${failed[*]}"
    exit 1
fi

echo "All passed: ${tests[*]}"
