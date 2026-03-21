#!/bin/bash

set -e

BUILD_DIR="build"
TEST_DIR="build/tests"
DISK_QUEUE_TMP="/tmp/test_disk_queue"
DISK_QUEUE_RECOVERY_TMP="/tmp/test_disk_queue_recovery"
FRONTIER_STORE_TMP="/tmp/test_frontier_queue"

cleanup() {
    [[ "$DISK_QUEUE_TMP" == /tmp/* ]] && rm -rf "$DISK_QUEUE_TMP"
    [[ "$DISK_QUEUE_RECOVERY_TMP" == /tmp/* ]] && rm -rf "$DISK_QUEUE_RECOVERY_TMP"
    [[ "$FRONTIER_STORE_TMP" == /tmp/* ]] && rm -rf "$FRONTIER_STORE_TMP"
}
trap cleanup EXIT
cleanup  # clear any stale data from previous runs

mkdir -p "$DISK_QUEUE_TMP"
mkdir -p "$DISK_QUEUE_RECOVERY_TMP"
mkdir -p "$FRONTIER_STORE_TMP"

if [ ! -d "$BUILD_DIR" ]; then
    mkdir "$BUILD_DIR"
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"

cmake -DCMAKE_BUILD_TYPE=Debug ..

make

cd ..

"$TEST_DIR"/test_string
"$TEST_DIR"/test_vector
"$TEST_DIR"/test_circular_buffer
"$TEST_DIR"/test_generic_hashblob
"$TEST_DIR"/test_disk_queue -f "$DISK_QUEUE_TMP"
"$TEST_DIR"/test_disk_queue_recovery -f "$DISK_QUEUE_RECOVERY_TMP"
"$TEST_DIR"/test_frontier_store -f "$FRONTIER_STORE_TMP"