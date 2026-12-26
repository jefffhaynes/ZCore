#!/usr/bin/env bash
#
# Compiles every header on its own, using tests/Headers, for the chips the apps use:
# those named, or all of them. run-native.sh does the same for native_sim.
#
#   tests/build-headers.sh [--fetch] [stm32n6|imxrt1052|nrf5340|nrf5340-ncs]...
#
# --fetch only downloads what the builds need. ZCORE_HEADERS_DIR is where downloads and
# builds are kept.

set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
ROOT=${ZCORE_HEADERS_DIR:-/tmp/zcore-headers}

ZEPHYR=https://github.com/zephyrproject-rtos/zephyr
NCS=https://github.com/nrfconnect/sdk-nrf
MODULES="cmsis cmsis_6 fatfs littlefs mbedtls segger"

# West would take the workspace that this names over the one it's run in.
unset ZEPHYR_BASE

# Sets what the build of one chip takes.
select_chip() {
    case $1 in
        stm32n6)
            board=stm32n6570_dk/stm32n657xx/sb
            sdk=$ZEPHYR version=v4.3.0 folder=zephyr
            modules="$MODULES hal_stm32" ;;
        imxrt1052)
            board=mimxrt1050_evk/mimxrt1052/hyperflash
            sdk=$ZEPHYR version=v4.5.1 folder=zephyr
            modules="$MODULES hal_nxp tf-psa-crypto" ;;
        nrf5340)
            board=nrf5340dk/nrf5340/cpuapp
            sdk=$ZEPHYR version=v4.5.1 folder=zephyr
            modules="$MODULES hal_nordic libmetal open-amp tf-psa-crypto" ;;
        nrf5340-ncs) # On Hawkeye's SDK.
            board=nrf5340dk/nrf5340/cpuapp
            sdk=$NCS version=v3.2.1 folder=nrf
            modules="$MODULES hal_nordic libmetal mcuboot nrfxlib oberon-psa-crypto open-amp zephyr"
            modules="$modules cmsis-dsp cmsis-nn hal_st zcbor" ;; # Only for build-hawkeye.sh.
        *)
            echo "Unknown chip: $1" >&2
            exit 1 ;;
    esac

    work=$ROOT/$1
}

fetch_sources() {
    # All of the modules would be several times the size.
    local manifest="manifest:
  projects:
    - name: $(basename "$sdk")
      url: $sdk
      revision: $version
      path: $folder
      import:
        name-allowlist: [${modules// /, }]"

    [ -f "$work/fetched.yml" ] && [ "$(cat "$work/fetched.yml")" = "$manifest" ] && return
    echo "Fetching $sdk $version"

    # West can't pick up a checkout that was cut off.
    rm -rf "$work"
    mkdir -p "$work/manifest"
    echo "$manifest" > "$work/manifest/west.yml"

    pip3 install -q --upgrade --target "$work/py" west

    if ! (
        cd "$work"
        export PYTHONPATH=$work/py PATH=$work/py/bin:$PATH
        west init -l manifest && west update --narrow -o=--depth=1
    ) > "$work/west.log" 2>&1; then
        tail -20 "$work/west.log"
        echo "Couldn't fetch $sdk $version" >&2
        exit 1
    fi

    pip3 install -q --upgrade --target "$work/py" "cmake>=3.20,<4" ninja -r "$work/zephyr/scripts/requirements-base.txt"
    cp "$work/manifest/west.yml" "$work/fetched.yml"
}

# The compiler that this Zephyr asks for.
fetch_toolchain() {
    local name
    name=zephyr-sdk-$(cat "$work/zephyr/SDK_VERSION")
    toolchain=$ROOT/$name

    [ -f "$toolchain/fetched" ] && return

    echo "Fetching $name"
    rm -rf "$toolchain"
    curl -fsSL --retry 3 "https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${name#zephyr-sdk-}/${name}_linux-$(uname -m)_minimal.tar.xz" \
        | tar xJ -C "$ROOT"

    if ! "$toolchain/setup.sh" -t arm-zephyr-eabi > "$toolchain/setup.log" 2>&1; then
        tail -20 "$toolchain/setup.log"
        echo "Couldn't fetch the Arm toolchain for $name" >&2
        exit 1
    fi

    touch "$toolchain/fetched"
}

fetch_only=
if [ "${1:-}" = --fetch ]; then
    fetch_only=1
    shift
fi

chips=("$@")
[ ${#chips[@]} -eq 0 ] && chips=(stm32n6 imxrt1052 nrf5340 nrf5340-ncs)

failed=()
for chip in "${chips[@]}"; do
    select_chip "$chip"
    fetch_sources
    fetch_toolchain

    [ -n "$fetch_only" ] && continue

    echo "== $chip"
    build=$ROOT/build/$chip
    rm -rf "$build"
    mkdir -p "$ROOT/build"

    environment=(PYTHONPATH="$work/py" PATH="$work/py/bin:$PATH" ZEPHYR_BASE="$work/zephyr"
        ZEPHYR_TOOLCHAIN_VARIANT=zephyr ZEPHYR_SDK_INSTALL_DIR="$toolchain")

    if ! env "${environment[@]}" cmake -GNinja -S "$REPO/tests/Headers" -B "$build" -DBOARD="$board" \
            -DUSER_CACHE_DIR="$work/cache" > "$build.configure.log" 2>&1; then
        tail -40 "$build.configure.log"; failed+=("$chip"); continue
    fi

    # Only the headers, not Zephyr, and all of them even if some fail.
    if ! env "${environment[@]}" ninja -C "$build" -k0 app > "$build.build.log" 2>&1; then
        # The first error in each header.
        errors=$(awk '/^FAILED:/ { first = 1 } first && /error:/ { if (!seen[$0]++) print; first = 0 }' "$build.build.log")
        echo "${errors:-$(tail -40 "$build.build.log")}" | sed "s|$REPO/tests/Headers/../../||"
        failed+=("$chip")
    fi
done

if [ ${#failed[@]} -ne 0 ]; then
    echo "FAILED: ${failed[*]}"
    exit 1
fi

[ -n "$fetch_only" ] || echo "All passed: ${chips[*]}"
