#!/usr/bin/env bash
#
# Builds the firmware of Hawkeye, an app that uses ZCore, with this copy of ZCore in place
# of its own.
#
#   tests/build-hawkeye.sh [--fetch] [hawkeye]
#
# hawkeye is a clone of its repository with the third_party submodules checked out. It isn't
# changed. --fetch only downloads what the build needs. ZCORE_HEADERS_DIR is where
# downloads and the build are kept, along with those of build-headers.sh.

set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
export ZCORE_HEADERS_DIR=${ZCORE_HEADERS_DIR:-/tmp/zcore-headers}

"$REPO/tests/build-headers.sh" --fetch nrf5340-ncs

sdk=$ZCORE_HEADERS_DIR/nrf5340-ncs
tools=$ZCORE_HEADERS_DIR/hawkeye-py

# The CMake in Nordic's toolchain. A newer one lets Zephyr's C++11 win over the app's C++20.
if [ ! -f "$tools/fetched" ]; then
    rm -rf "$tools"
    pip3 install -q --target "$tools" cmake==3.21.0 ninja \
        -r "$sdk/zephyr/scripts/requirements-base.txt" -r "$sdk/bootloader/mcuboot/scripts/requirements.txt"
    touch "$tools/fetched"
fi

if [ "${1:-}" = --fetch ]; then
    exit
fi

hawkeye=${1:?Where is Hawkeye?}
source=$ZCORE_HEADERS_DIR/build/Hawkeye-source
build=$ZCORE_HEADERS_DIR/build/Hawkeye

rm -rf "$source" "$build"

# What git tracks in one folder of it, as a working copy can hold far more.
copy() {
    mkdir -p "$source/$1"
    git -C "$hawkeye/$1" ls-files -z | tar c -C "$hawkeye/$1" --null --no-recursion -T - | tar x -C "$source/$1"
}

copy .
for module in "$hawkeye"/third_party/*/; do
    copy "third_party/$(basename "$module")"
done

rmdir "$source/src/Core"
ln -s "$REPO" "$source/src/Core"

# Any key will do, as no light gets this build.
openssl ecparam -genkey -name prime256v1 -noout -out "$source/voxel.pem"

export PYTHONPATH=$tools PATH=$tools/bin:$PATH ZEPHYR_BASE=$sdk/zephyr
export ZEPHYR_TOOLCHAIN_VARIANT=zephyr ZEPHYR_SDK_INSTALL_DIR=$ZCORE_HEADERS_DIR/zephyr-sdk-$(cat "$sdk/zephyr/SDK_VERSION")
cd "$sdk"

if ! cmake -GNinja -S zephyr/share/sysbuild -B "$build" -DAPP_DIR="$source" -DBOARD=v1/nrf5340/cpuapp \
        -DBOARD_ROOT="$source" -DHAWKEYE_INSTALL_DFU_PACKAGE=OFF -DUSER_CACHE_DIR="$sdk/cache" \
        > "$build.configure.log" 2>&1; then
    tail -40 "$build.configure.log"
    exit 1
fi

if ! ninja -C "$build" > "$build.build.log" 2>&1; then
    { grep -E 'error|overflowed' -A3 "$build.build.log" || tail -40 "$build.build.log"; } | head -100
    exit 1
fi

echo "Hawkeye builds"
