#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
TEST_BIN="$BUILD_DIR/tests/test_constraint_solver_query"
TEST_WORKDIR="$BUILD_DIR"

URL_FILE="${1:-$SCRIPT_DIR/tests/links.txt}"
QUERY_FILE="${2:-$SCRIPT_DIR/tests/queries.txt}"

usage() {
    echo "Usage: $0 [url_file] [query_file]"
    echo "Defaults:"
    echo "  url_file   $SCRIPT_DIR/tests/links.txt"
    echo "  query_file $SCRIPT_DIR/tests/queries.txt"
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
    usage
    exit 0
fi

if [[ ! -f "$URL_FILE" ]]; then
    echo "URL file not found: $URL_FILE"
    exit 1
fi

if [[ ! -f "$QUERY_FILE" ]]; then
    echo "Query file not found: $QUERY_FILE"
    exit 1
fi

if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Debug -Wno-dev
fi

cmake --build "$BUILD_DIR" --target test_constraint_solver_query -j"$(nproc)"

cd "$TEST_WORKDIR"
"$TEST_BIN" "$URL_FILE" "$QUERY_FILE"
