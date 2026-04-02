#!/bin/bash

set -e

BUILD_DIR="build"
NUMBER=10000
CHUNKS=1

usage() {
    echo "Usage: $0 [-r] [-d] [-m] [--number <n>] [--chunks <n>]"
    echo "  -r  force full rebuild (default: incremental)"
    echo "  -d  debug mode (Debug build, output to terminal)"
    echo "  -m  multi-process mode (3 processes with numbered files)"
    echo "      single-process mode uses hosts.txt, seed_list.txt, ./storage/working/"
    exit 1
}

FORCE_REBUILD=0
MULTI=0
DEBUG=0

while [[ "$#" -gt 0 ]]; do
    case $1 in
        -r) FORCE_REBUILD=1 ;;
        -d) DEBUG=1 ;;
        -m) MULTI=1 ;;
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

if [[ "$MULTI" == 1 ]]; then
    FOLDER0="./storage/working0/"
    FOLDER1="./storage/working1/"
    FOLDER2="./storage/working2/"
    SEED0="./storage/seed_list0.txt"
    SEED1="./storage/seed_list1.txt"
    SEED2="./storage/seed_list2.txt"
    HOSTS0="./storage/hosts0.txt"
    HOSTS1="./storage/hosts1.txt"
    HOSTS2="./storage/hosts2.txt"

    for SEED in "$SEED0" "$SEED1" "$SEED2"; do
        [ ! -f "$SEED" ] && { echo "Seed file $SEED does not exist."; exit 1; }
    done
    for HOSTS in "$HOSTS0" "$HOSTS1" "$HOSTS2"; do
        [ ! -f "$HOSTS" ] && { echo "Hosts file $HOSTS does not exist."; exit 1; }
    done
    for FOLDER in "$FOLDER0" "$FOLDER1" "$FOLDER2"; do
        [ ! -d "$FOLDER" ] && { echo "Creating $FOLDER..."; mkdir -p "$FOLDER"; }
    done

    FOLDER0=$(realpath "$FOLDER0")
    FOLDER1=$(realpath "$FOLDER1")
    FOLDER2=$(realpath "$FOLDER2")
    SEED0=$(realpath "$SEED0")
    SEED1=$(realpath "$SEED1")
    SEED2=$(realpath "$SEED2")
    HOSTS0=$(realpath "$HOSTS0")
    HOSTS1=$(realpath "$HOSTS1")
    HOSTS2=$(realpath "$HOSTS2")
else
    FOLDER="./storage/working/"
    SEED="./storage/seed_list.txt"
    HOSTS="./storage/hosts.txt"

    [ ! -f "$SEED" ]   && { echo "Seed file $SEED does not exist.";  exit 1; }
    [ ! -f "$HOSTS" ]  && { echo "Hosts file $HOSTS does not exist."; exit 1; }
    [ ! -d "$FOLDER" ] && { echo "Creating $FOLDER..."; mkdir -p "$FOLDER"; }

    FOLDER=$(realpath "$FOLDER")
    SEED=$(realpath "$SEED")
    HOSTS=$(realpath "$HOSTS")
fi

BUILD_DIR=$(realpath "$BUILD_DIR")

if [[ "$FORCE_REBUILD" == 1 ]]; then
    rm -rf "$BUILD_DIR"
fi

mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
if [[ "$DEBUG" == 1 ]]; then
    BUILD_TYPE="Debug"
else
    BUILD_TYPE="Release"
fi
cmake -DCMAKE_BUILD_TYPE=$BUILD_TYPE .. -Wno-dev
make -j"$(sysctl -n hw.ncpu)" index

if [[ "$MULTI" == 1 ]]; then
    pids=()
    ./index --folder "$FOLDER0" --seed "$SEED0" --number "$NUMBER" --chunks "$CHUNKS" --machine 0 --hosts "$HOSTS0" > ../output0.txt 2>&1 & pids+=($!)
    ./index --folder "$FOLDER1" --seed "$SEED1" --number "$NUMBER" --chunks "$CHUNKS" --machine 1 --hosts "$HOSTS1" > ../output1.txt 2>&1 & pids+=($!)
    ./index --folder "$FOLDER2" --seed "$SEED2" --number "$NUMBER" --chunks "$CHUNKS" --machine 2 --hosts "$HOSTS2" > ../output2.txt 2>&1 & pids+=($!)

    all_ok=1
    for pid in "${pids[@]}"; do
        if ! wait "$pid"; then
            echo "process $pid exited with error code $?"
            all_ok=0
        fi
    done

    if [[ "$all_ok" == 0 ]]; then
        echo "one or more index processes failed"
        exit 1
    fi
else
    ./index --folder "$FOLDER" --seed "$SEED" --number "$NUMBER" --chunks "$CHUNKS" --machine 0 --hosts "$HOSTS" > ../output.txt 2>&1
fi

# ./index -h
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
