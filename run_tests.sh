#!/bin/bash

set -e

BUILD_DIR="build"
DISK_QUEUE_TMP="/tmp/test_disk_queue"
FRONTIER_QUEUE_TMP="/tmp/test_frontier_queue"

cleanup() {
    rm -rf "$DISK_QUEUE_TMP"
    rm -rf "$FRONTIER_QUEUE_TMP"
}
trap cleanup EXIT
cleanup  # clear any stale data from previous runs

mkdir -p "$DISK_QUEUE_TMP"
mkdir -p "$FRONTIER_QUEUE_TMP"

if [ ! -d "$BUILD_DIR" ]; then
    mkdir "$BUILD_DIR"
fi

cd "$BUILD_DIR"

cmake -DCMAKE_BUILD_TYPE=Debug ..

make

./test_string
./test_vector
./test_disk_queue -f "$DISK_QUEUE_TMP"
./test_frontier_queue -f "$FRONTIER_QUEUE_TMP"