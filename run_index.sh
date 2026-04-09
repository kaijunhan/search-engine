#!/bin/bash

set -e

READ_PATH="../storage/working/crawler"
WRITE_PATH="../storage/working/indexer"
LINKS_PER_CHUNK=100
NUM_CHUNKS=15

usage() {
    echo "Usage: $0 [-r read_path] [-w write_path] [-n links_per_chunk] [-c num_chunks]"
    echo "Defaults:"
    echo "  read_path        $READ_PATH"
    echo "  write_path       $WRITE_PATH"
    echo "  links_per_chunk  $LINKS_PER_CHUNK"
    echo "  num_chunks       $NUM_CHUNKS"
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

cd "$(dirname "$0")/build"
./index -r "$READ_PATH" -w "$WRITE_PATH" -n "$LINKS_PER_CHUNK" -c "$NUM_CHUNKS" 