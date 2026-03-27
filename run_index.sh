#!/bin/bash

set -e

BUILD_DIR="build"
FOLDER0="./storage/working0/"
FOLDER1="./storage/working1/"
FOLDER2="./storage/working2/"
SEED0="./storage/seed_list0.txt"
SEED1="./storage/seed_list1.txt"
SEED2="./storage/seed_list2.txt"
NUMBER=10000
CHUNKS=2
HOSTS0="./storage/hosts0.txt"
HOSTS1="./storage/hosts1.txt"
HOSTS2="./storage/hosts2.txt"

usage() {
    echo "Usage: $0 [--number <n>] [--chunks <n>]"
    exit 1
}

while [[ "$#" -gt 0 ]]; do
    case $1 in
        --number)
            [[ -z "$2" ]] && { echo "Missing value for --number"; usage; }
            NUMBER="$2"; shift ;;
        --chunks)
            [[ -z "$2" ]] && { echo "Missing value for --chunks"; usage; }
            CHUNKS="$2"; shift ;;
        *) echo "Unknown parameter passed: $1"; usage ;;
    esac
    shift
done

for SEED in "$SEED0" "$SEED1" "$SEED2"; do
    if [ ! -f "$SEED" ]; then
        echo "Seed file $SEED does not exist."
        exit 1
    fi
done

for HOSTS in "$HOSTS0" "$HOSTS1" "$HOSTS2"; do
    if [ ! -f "$HOSTS" ]; then
        echo "Hosts file $HOSTS does not exist."
        exit 1
    fi
done

for FOLDER in "$FOLDER0" "$FOLDER1" "$FOLDER2"; do
    if [ ! -d "$FOLDER" ]; then
        echo "Folder $FOLDER does not exist. Creating it..."
        mkdir -p "$FOLDER"
    fi
done

# use abs path since relative paths may break
FOLDER0=$(realpath "$FOLDER0")
FOLDER1=$(realpath "$FOLDER1")
FOLDER2=$(realpath "$FOLDER2")
SEED0=$(realpath "$SEED0")
SEED1=$(realpath "$SEED1")
SEED2=$(realpath "$SEED2")
HOSTS0=$(realpath "$HOSTS0")
HOSTS1=$(realpath "$HOSTS1")
HOSTS2=$(realpath "$HOSTS2")
BUILD_DIR=$(realpath "$BUILD_DIR")

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

cd "$BUILD_DIR"

cmake -DCMAKE_BUILD_TYPE=Release ..

make index

# Builds the index for a search engine
# Usage:
#   IndexBuilder [OPTION...]

#   -h, --help         Print help
#   -f, --folder arg   Working folder
#   -s, --seed arg     Seed list filepath (default: "")
#   -n, --number arg   Number of links per index chunk
#   -c, --chunks arg   Number of index chunks to make
#   -m, --machine arg  Machine number of this process
#   -H, --hosts arg    Hosts file (host:port per line, line N = machine N) 
#                      (default: "")

./index --folder "$FOLDER0" --seed "$SEED0" --number "$NUMBER" --chunks "$CHUNKS" --machine 0 --hosts "$HOSTS0" > ../output0.txt 2>&1 &
./index --folder "$FOLDER1" --seed "$SEED1" --number "$NUMBER" --chunks "$CHUNKS" --machine 1 --hosts "$HOSTS1" > ../output1.txt 2>&1 &
./index --folder "$FOLDER2" --seed "$SEED2" --number "$NUMBER" --chunks "$CHUNKS" --machine 2 --hosts "$HOSTS2" > ../output2.txt 2>&1 &
wait

