#!/usr/bin/env bash
# Build and run the offline engine tests.
# Usage: tests/run_tests.sh [output-dir-for-wavs] [section-number]   (no section = run everything)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:-$here/out}"
mkdir -p "$out"
g++ -std=c++17 -O2 -march=x86-64-v2 -ffast-math -fno-finite-math-only -Wall -Wextra -o "$out/engine_test" "$here/engine_test.cpp"
"$out/engine_test" "$out" "${2:-}"
