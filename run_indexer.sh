#!/bin/bash

set -e

# CRAWLER_PARENT_PATH="/storage/working"
# INDEX_PARENT_PATH="/storage/working"

CRAWLER_PARENT_PATH="/mnt/data1/subdata"
INDEX_PARENT_PATH="/mnt/indexdata/subdata"
READ_PATH="$CRAWLER_PARENT_PATH/crawler"
WRITE_PATH="$INDEX_PARENT_PATH/index"

read -p "Enter links per chunk [default: 100000]: " LINKS_PER_CHUNK
LINKS_PER_CHUNK=${LINKS_PER_CHUNK:-100000}

read -p "Enter max number of chunks [default: 20]: " NUM_CHUNKS
NUM_CHUNKS=${NUM_CHUNKS:-20}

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

echo -e $'\033[1;36mHave you made sure to set num_index_threads in index_config.h and checked to make sure index_threads.cpp has getLinkTier() properly commented? (type y/n)\033[0m'

read -r response
if [[ "$response" != "y" && "$response" != "Y" ]]; then
    echo "Aborting."
    exit 1
fi

cd "$(dirname "$0")/build"

if [ "$FORCE_DELETE" -eq 1 ]; then
    echo "Forcing a fresh start. Deleting existing index at $WRITE_PATH..."
    rm -rf "$WRITE_PATH"
fi

nohup bash -c './index -r "'"$READ_PATH"'" -w "'"$WRITE_PATH"'" -n "'"$LINKS_PER_CHUNK"'" -c "'"$NUM_CHUNKS"'" > "'"$INDEX_PARENT_PATH"'/index_output.txt" 2>&1 && bash "'"$SCRIPT_DIR"'/stat_all.sh" "'"$WRITE_PATH"'" >> "'"$INDEX_PARENT_PATH"'/index_output.txt"' &