#!/usr/bin/env bash
# Called from the harness root in a fresh job. Never use a fallback SDK.
set -euo pipefail
case "$1" in
  baseline) expected=d5bd5b0a03f8bcbb63ddf85b06754bbb76991bb4 ;;
  ptah25)   expected=7e4a15da608fadd755ce8c277b68815109bd53cc ;;
  *) exit 1 ;;
esac
actual=$(git -C .sdk rev-parse HEAD)
echo "SDK $1: $actual (expected $expected)"
test "$actual" = "$expected"
cmake -S . -B build -DCOGNITIVE_SDK_SOURCE_DIR="$PWD/.sdk"
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --no-tests=error --output-junit results.xml
python3 -I ci/require_tests.py "$1" build/results.xml

# Both projects ship a ptah-verify and adi/ptah.hpp. Never overlay installs.
cmake --install build/adi_cog_sub --prefix "$PWD/install-sdk"
python3 -I .sdk/tests/ptah_regression.py "$PWD/install-sdk/bin/ptah-verify"
