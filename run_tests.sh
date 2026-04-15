#!/bin/bash

set -e

BUILD_DIR="build"
TEST_DIR="build/tests"
DISK_QUEUE_TMP="/tmp/test_disk_queue"
DISK_QUEUE_RECOVERY_TMP="/tmp/test_disk_queue_recovery"
DISK_QUEUE_VIEWER_TMP="/tmp/test_disk_queue_viewer"
FRONTIER_STORE_TMP="/tmp/test_frontier_queue"
BLOOM_FILTER_TMP="/tmp/test_bloom_filter"
INDEX_CHUNK_WRITER_TMP="/tmp/test_index_chunk_writer"

export BANNED_WORDS_PATH="$(pwd)/storage/banned_words"
export RESTRICTED_WORDS_PATH="$(pwd)/storage/restricted_words"
export WEIGHTS_PATH="$(pwd)/storage/weights"
export STOPWORDS_PATH="$(pwd)/storage/stopwords/stopwords_cleaned_v1.txt"
export ENGLISH_WORDS_PATH="$(pwd)/storage/english_dictionary.txt"

cleanup() {
    [[ "$DISK_QUEUE_TMP" == /tmp/* ]] && rm -rf "$DISK_QUEUE_TMP"
    [[ "$DISK_QUEUE_RECOVERY_TMP" == /tmp/* ]] && rm -rf "$DISK_QUEUE_RECOVERY_TMP"
    [[ "$FRONTIER_STORE_TMP" == /tmp/* ]] && rm -rf "$FRONTIER_STORE_TMP"
    [[ "$BLOOM_FILTER_TMP" == /tmp/* ]] && rm -rf "$BLOOM_FILTER_TMP"
    [[ "$INDEX_CHUNK_WRITER_TMP" == /tmp/* ]] && rm -rf "$INDEX_CHUNK_WRITER_TMP"
}
trap cleanup EXIT
cleanup

mkdir -p "$DISK_QUEUE_TMP" "$DISK_QUEUE_RECOVERY_TMP" "$FRONTIER_STORE_TMP" "$BLOOM_FILTER_TMP" "$INDEX_CHUNK_WRITER_TMP"

if [[ "$1" == "-r" ]]; then
    rm -rf "$BUILD_DIR"
fi

mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
cmake -DCMAKE_BUILD_TYPE=Debug .. -Wno-dev
make -j"$(nproc)"
cd ..

"$TEST_DIR"/test_string
"$TEST_DIR"/test_types
"$TEST_DIR"/test_vector
"$TEST_DIR"/test_hashtable
"$TEST_DIR"/test_hashset
"$TEST_DIR"/test_circular_buffer
"$TEST_DIR"/test_generic_hashblob
"$TEST_DIR"/test_parsed_html_data
# "$TEST_DIR"/test_index_chunk_writer -f "$INDEX_CHUNK_WRITER_TMP"
# "$TEST_DIR"/test_index_views
"$TEST_DIR"/test_isr
"$TEST_DIR"/test_safe_create
"$TEST_DIR"/test_disk_queue -f "$DISK_QUEUE_TMP"
"$TEST_DIR"/test_disk_queue_recovery -f "$DISK_QUEUE_RECOVERY_TMP"
"$TEST_DIR"/test_disk_queue_viewer -f "$DISK_QUEUE_VIEWER_TMP"
"$TEST_DIR"/test_frontier_store -f "$FRONTIER_STORE_TMP"
"$TEST_DIR"/test_bloom_filter -f "$BLOOM_FILTER_TMP"
