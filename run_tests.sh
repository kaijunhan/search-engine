#!/bin/bash

set -e

BUILD_DIR="build"
TEST_DIR="build/tests"
DISK_QUEUE_TMP="/tmp/test_disk_queue"
DISK_QUEUE_RECOVERY_TMP="/tmp/test_disk_queue_recovery"
FRONTIER_STORE_TMP="/tmp/test_frontier_queue"
BLOOM_FILTER_TMP="/tmp/test_bloom_filter"

cleanup() {
    [[ "$DISK_QUEUE_TMP" == /tmp/* ]] && rm -rf "$DISK_QUEUE_TMP"
    [[ "$DISK_QUEUE_RECOVERY_TMP" == /tmp/* ]] && rm -rf "$DISK_QUEUE_RECOVERY_TMP"
    [[ "$FRONTIER_STORE_TMP" == /tmp/* ]] && rm -rf "$FRONTIER_STORE_TMP"
    [[ "$BLOOM_FILTER_TMP" == /tmp/* ]] && rm -rf "$BLOOM_FILTER_TMP"
}
trap cleanup EXIT
cleanup

mkdir -p "$DISK_QUEUE_TMP"
mkdir -p "$DISK_QUEUE_RECOVERY_TMP"
mkdir -p "$FRONTIER_STORE_TMP"
mkdir -p "$BLOOM_FILTER_TMP"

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
"$TEST_DIR"/test_hashtable
"$TEST_DIR"/test_circular_buffer
"$TEST_DIR"/test_generic_hashblob
"$TEST_DIR"/test_disk_queue -f "$DISK_QUEUE_TMP"
"$TEST_DIR"/test_disk_queue_recovery -f "$DISK_QUEUE_RECOVERY_TMP"
"$TEST_DIR"/test_frontier_store -f "$FRONTIER_STORE_TMP"
"$TEST_DIR"/test_bloom_filter -f "$BLOOM_FILTER_TMP"