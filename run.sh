#!/bin/bash

set -e

BUILD_DIR="build"
FOLDER="/home/kit/desktop/work/sem8/eecs498/search-engine/storage/tmp/frontier"
SEED="/home/kit/desktop/work/sem8/eecs498/search-engine/storage/seed_list.txt"

usage() {
    echo "Usage: $0 [--folder <folder_path>] [--seed <seed_value>]"
    exit 1
}

while [[ "$#" -gt 0 ]]; do
    case $1 in
        --folder) FOLDER="$2"; shift ;; 
        --seed) SEED="$2"; shift ;; 
        *) echo "Unknown parameter passed: $1"; usage ;; 
    esac
    shift
done

# use abs path since relative paths may break frontier_queue_init
FOLDER=$(realpath "$FOLDER")
SEED=$(realpath "$SEED")

if [ ! -d "$FOLDER" ]; then
    echo "Folder $FOLDER does not exist. Creating it..."
    mkdir -p "$FOLDER"
fi


if [ ! -d "$BUILD_DIR" ]; then
    mkdir "$BUILD_DIR"
fi

cd "$BUILD_DIR"

cmake ..

make

./frontier_queue_init --folder "$FOLDER" --seed "$SEED"

#TODO: add main driver or anything else to init