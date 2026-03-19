#!/bin/bash

set -e

BUILD_DIR="build"
FOLDER="/home/kit/desktop/work/sem8/eecs498/search-engine/storage/working/"
SEED="/home/kit/desktop/work/sem8/eecs498/search-engine/storage/seed_list.txt"
NUMBER=100
CHUNKS=2
MACHINE=0
TOTAL=1

usage() {
    echo "Usage: $0 [--folder <folder_path>] [--seed <seed_path>] [--number <n>] [--chunks <n>] [--machine <n>] [--total <n>]"
    exit 1
}

while [[ "$#" -gt 0 ]]; do
    case $1 in
        --folder)
            [[ -z "$2" ]] && { echo "Missing value for --folder"; usage; }
            FOLDER="$2"; shift ;;
        --seed)
            [[ -z "$2" ]] && { echo "Missing value for --seed"; usage; }
            SEED="$2"; shift ;;
        --number)
            [[ -z "$2" ]] && { echo "Missing value for --number"; usage; }
            NUMBER="$2"; shift ;;
        --chunks)
            [[ -z "$2" ]] && { echo "Missing value for --chunks"; usage; }
            CHUNKS="$2"; shift ;;
        --machine)
            [[ -z "$2" ]] && { echo "Missing value for --machine"; usage; }
            MACHINE="$2"; shift ;;
        --total)
            [[ -z "$2" ]] && { echo "Missing value for --total"; usage; }
            TOTAL="$2"; shift ;;
        *) echo "Unknown parameter passed: $1"; usage ;;
    esac
    shift
done

if [ ! -f "$SEED" ]; then
    echo "Seed file $SEED does not exist."
    exit 1
fi

if [ ! -d "$FOLDER" ]; then
    echo "Folder $FOLDER does not exist. Creating it..."
    mkdir -p "$FOLDER"
fi

if [ ! -d "$BUILD_DIR" ]; then
    mkdir "$BUILD_DIR"
fi

# use abs path since relative paths may break
FOLDER=$(realpath "$FOLDER")
SEED=$(realpath "$SEED")
BUILD_DIR=$(realpath "$BUILD_DIR")

cd "$BUILD_DIR"

cmake -DCMAKE_BUILD_TYPE=Debug ..

make

# Builds the index for a search engine
# Usage:
#   IndexBuilder [OPTION...]

#   -h, --help         Print help
#   -f, --folder arg   Working folder
#   -s, --seed arg     Seed list filepath
#   -n, --number arg   Number of links per index chunk
#   -c, --chunks arg   Number of index chunks to make
#   -m, --machine arg  Machine number of this process
#   -t, --total arg    Total number of machines running

./index --folder "$FOLDER" --seed "$SEED" --number "$NUMBER" --chunks "$CHUNKS" --machine "$MACHINE" --total "$TOTAL"

