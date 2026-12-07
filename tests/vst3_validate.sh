#!/usr/bin/env bash
# Runs Steinberg's VST3 validator on a plugin bundle, in its extensive mode. The GitHub builds use it on Linux, macOS
# and Windows (in Git Bash there).
#
#   tests/vst3_validate.sh <DeepField.vst3> [work-dir]
#
# The first run fetches the parts of the VST 3 SDK that the validator needs into work-dir and builds the validator
# with CMake; later runs reuse it. The SDK is only used for this test and is not part of Deep Field.
set -euo pipefail
tag=${VST3SDK_TAG:-v3.8.1_build_84}
exe=""
case "$(uname -s)" in MINGW* | MSYS* | CYGWIN*) exe=".exe" ;; esac
native_path() { if [ -n "$exe" ]; then cygpath -w "$1"; else printf '%s\n' "$1"; fi; }
unix_path() { if [ -n "$exe" ]; then cygpath -u "$1"; else printf '%s\n' "$1"; fi; }

arg=$(unix_path "$1")
bundle=$(cd "$(dirname "$arg")" && pwd)/$(basename "$arg")
work=$(unix_path "${2:-${RUNNER_TEMP:-/tmp}/vst3sdk}")
validator="$work/validator$exe"

if [ ! -x "$validator" ]; then
    if [ ! -d "$work/src" ]; then
        git clone --quiet --depth 1 --branch "$tag" https://github.com/steinbergmedia/vst3sdk.git "$work/src"
        git -C "$work/src" submodule update --quiet --init --depth 1 base cmake pluginterfaces public.sdk
    fi
    cmake -S "$(native_path "$work/src")" -B "$(native_path "$work/build")" -DCMAKE_BUILD_TYPE=Release \
        -DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF -DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=OFF \
        -DSMTG_ENABLE_VSTGUI_SUPPORT=OFF -DSMTG_RUN_VST_VALIDATOR=OFF > "$work/cmake.log" \
        || { cat "$work/cmake.log"; exit 1; }
    cmake --build "$(native_path "$work/build")" --config Release --target validator --parallel 4 > "$work/build.log" \
        || { tail -60 "$work/build.log"; exit 1; }
    built=$(find "$work/build" -type f -name "validator$exe" ! -path "*CMakeFiles*" | head -1)
    [ -n "$built" ] || { echo "the validator was built, but it is not in $work/build"; tail -20 "$work/build.log"; exit 1; }
    cp "$built" "$validator"
fi

echo "VST3 validator ($tag) on $bundle"
"$validator" -e "$(native_path "$bundle")"
