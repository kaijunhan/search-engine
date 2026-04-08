#!/usr/bin/env bash

set -euo pipefail

# Usage:
#   chmod u+x run_query.sh
#   ./run_query.sh [port] [root_directory] [output_file]
#   curl -i "http://127.0.0.1:8080/search?q=cat+bird"
# Defaults:
#   port=8080
#   root_directory=<repo root>
#   output_file=<repo root>/query_output.txt

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
PORT="${1:-8080}"
INDEX_LOC="../storage/working/index/"
OUTPUT_FILE="${3:-$SCRIPT_DIR/query_output.txt}"

mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"

cmake ..
make query -j4

"$BUILD_DIR/query" --port "$PORT" --indexlocation "$INDEX_LOC" > "$OUTPUT_FILE" 2>&1
