#!/usr/bin/env bash
# Configures, builds, and tests config-validator-diff from a clean clone:
#   - Debug build + CTest (43 GoogleTest cases across json_pointer, json_loader,
#     schema, diff, policy)
#   - AddressSanitizer build + CTest
#   - UndefinedBehaviorSanitizer build + CTest
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

if ! command -v cmake >/dev/null 2>&1; then
  echo "cmake not found on PATH; bootstrapping a project-local copy via pip (no sudo, no global install)..."
  python3 -m venv "$ROOT_DIR/.venv"
  "$ROOT_DIR/.venv/bin/pip" install --quiet --upgrade pip
  "$ROOT_DIR/.venv/bin/pip" install --quiet cmake ninja
  export PATH="$ROOT_DIR/.venv/bin:$PATH"
fi

GENERATOR="Unix Makefiles"
if command -v ninja >/dev/null 2>&1; then
  GENERATOR="Ninja"
fi

build_and_test() {
  local dir="$1"
  shift
  echo "=== Configuring $dir ($*) ==="
  cmake -S . -B "$dir" -G "$GENERATOR" -DCMAKE_BUILD_TYPE=Debug "$@"
  echo "=== Building $dir ==="
  cmake --build "$dir"
  echo "=== Testing $dir ==="
  ctest --test-dir "$dir" --output-on-failure
}

build_and_test build
build_and_test build-asan -DENABLE_ASAN=ON
build_and_test build-ubsan -DENABLE_UBSAN=ON

echo
echo "All builds and tests passed. Try the CLI:"
echo "  ./build/config-validator-diff validate --schema testdata/schema.json --config testdata/good_config.json"
echo "  ./build/config-validator-diff diff --old testdata/config_v1.json --new testdata/config_v2.json"
