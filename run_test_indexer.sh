#!/bin/bash

set -e

DIR_PATH="storage/working"
# DIR_PATH="/mnt/data1/subdata"
READ_PATH="$DIR_PATH/crawler"
WRITE_PATH="$DIR_PATH/index"
LINKS_PER_CHUNK=1000
NUM_CHUNKS=100

export BANNED_WORDS_PATH="$(pwd)/storage/banned_words"
export RESTRICTED_WORDS_PATH="$(pwd)/storage/restricted_words"
export WEIGHTS_PATH="$(pwd)/storage/weights"
export STOPWORDS_PATH="$(pwd)/storage/stopwords/stopwords_cleaned_v1.txt"
export ENGLISH_WORDS_PATH="$(pwd)/storage/english_dictionary.txt"

FORCE_DELETE=0
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

usage() {
    echo "Usage: $0 [-r read_path] [-w write_path] [-n links_per_chunk] [-c num_chunks] [-f (force fresh start)]"
    echo "Defaults:"
    echo "  read_path        $READ_PATH"
    echo "  write_path       $WRITE_PATH"
    echo "  links_per_chunk  $LINKS_PER_CHUNK"
    echo "  num_chunks       $NUM_CHUNKS"
    echo "  force_delete is false"
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -r|--read)
            READ_PATH="$2"
            shift 2
            ;;
        -w|--write)
            WRITE_PATH="$2"
            shift 2
            ;;
        -n|--number)
            LINKS_PER_CHUNK="$2"
            shift 2
            ;;
        -c|--chunks)
            NUM_CHUNKS="$2"
            shift 2
            ;;
        -f|--force)
            FORCE_DELETE=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown argument: $1"
            usage
            exit 1
            ;;
    esac
done

if [[ "$READ_PATH" != /* ]]; then
    READ_PATH="$SCRIPT_DIR/$READ_PATH"
fi

if [[ "$WRITE_PATH" != /* ]]; then
    WRITE_PATH="$SCRIPT_DIR/$WRITE_PATH"
fi

export WEIGHTS_PATH="$SCRIPT_DIR/storage/weights"

echo -e $'\033[1;36mHave you made sure to set num_index_threads in index_config.h and checked to make sure index_threads.cpp getLinkTier() is having each thread assigned to only one tier? (type y/n)\033[0m'
read -r response
if [[ "$response" != "y" && "$response" != "Y" ]]; then
    echo "Aborting."
    exit 1
fi

cd "$SCRIPT_DIR/build"

if [ "$FORCE_DELETE" -eq 1 ]; then
    echo "Forcing a fresh start. Deleting existing index at $WRITE_PATH..."
    rm -rf "$WRITE_PATH"
fi

mkdir $WRITE_PATH
./index -r "$READ_PATH" -w "$WRITE_PATH" -n "$LINKS_PER_CHUNK" -c "$NUM_CHUNKS" 

cd "tests"
./test_indexer -r "$READ_PATH" -w "$WRITE_PATH" -n "$LINKS_PER_CHUNK" -c "$NUM_CHUNKS" 
