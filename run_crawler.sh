export WEIGHTS_PATH=../storage/weights
#!/bin/bash

set -e

BUILD_DIR="build"
NUMBER=1000000

usage() {
    echo "Usage: $0 [-r] [-d] [-m] [--number <n>]"
    echo "  -r  force full rebuild (default: incremental)"
    echo "  -d  debug mode (Debug build, output to terminal)"
    echo "  -m  multi-process mode (3 processes with numbered files)"
    echo "      single-process mode uses hosts.txt, seed_list.txt, ./storage/working/"
    exit 1
}

FORCE_REBUILD=0
MULTI=0
DEBUG=0

BANNED="./storage/banned.txt"

while [[ "$#" -gt 0 ]]; do
    case $1 in
        -r) FORCE_REBUILD=1 ;;
        -d) DEBUG=1 ;;
        -m) MULTI=1 ;;
        --number)
            [[ -z "$2" ]] && { echo "Missing value for --number"; usage; }
            NUMBER="$2"; shift ;;
        *) echo "Unknown parameter passed: $1"; usage ;;
    esac
    shift
done

[ ! -f "$BANNED" ] && { echo "Ban list file $BANNED does not exist."; exit 1; }
BANNED=$(realpath "$BANNED")

if [[ "$MULTI" == 1 ]]; then
    FOLDER0="/mnt/test-498/working0/"
    FOLDER1="/mnt/test-498/working1/"
    FOLDER2="/mnt/test-498/working2/"
    FOLDER3="/mnt/test-498/working3/"
    FOLDER4="/mnt/test-498/working4/"
    FOLDER5="/mnt/test-498/working5/"
    SEED0="./storage/seed_list0.txt"
    SEED1="./storage/seed_list1.txt"
    SEED2="./storage/seed_list2.txt"
    SEED3="./storage/seed_list3.txt"
    SEED4="./storage/seed_list4.txt"
    SEED5="./storage/seed_list5.txt"
    HOSTS0="./storage/hosts0.txt"
    HOSTS1="./storage/hosts1.txt"
    HOSTS2="./storage/hosts2.txt"
    HOSTS3="./storage/hosts3.txt"
    HOSTS4="./storage/hosts4.txt"
    HOSTS5="./storage/hosts5.txt"

    for SEED in "$SEED0" "$SEED1" "$SEED2" "$SEED3" "$SEED4" "$SEED5"; do
        [ ! -f "$SEED" ] && { echo "Seed file $SEED does not exist."; exit 1; }
    done
    for HOSTS in "$HOSTS0" "$HOSTS1" "$HOSTS2" "$HOSTS3" "$HOSTS4" "$HOSTS5"; do
        [ ! -f "$HOSTS" ] && { echo "Hosts file $HOSTS does not exist."; exit 1; }
    done
    for FOLDER in "$FOLDER0" "$FOLDER1" "$FOLDER2" "$FOLDER3" "$FOLDER4" "$FOLDER5"; do
        [ ! -d "$FOLDER" ] && { echo "Creating $FOLDER..."; mkdir -p "$FOLDER"; }
    done

    FOLDER0=$(realpath "$FOLDER0")
    FOLDER1=$(realpath "$FOLDER1")
    FOLDER2=$(realpath "$FOLDER2")
    FOLDER3=$(realpath "$FOLDER3")
    FOLDER4=$(realpath "$FOLDER4")
    FOLDER5=$(realpath "$FOLDER5")
    SEED0=$(realpath "$SEED0")
    SEED1=$(realpath "$SEED1")
    SEED2=$(realpath "$SEED2")
    SEED3=$(realpath "$SEED3")
    SEED4=$(realpath "$SEED4")
    SEED5=$(realpath "$SEED5")
    HOSTS0=$(realpath "$HOSTS0")
    HOSTS1=$(realpath "$HOSTS1")
    HOSTS2=$(realpath "$HOSTS2")
    HOSTS3=$(realpath "$HOSTS3")
    HOSTS4=$(realpath "$HOSTS4")
    HOSTS5=$(realpath "$HOSTS5")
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
make -j 4 crawl

if [[ "$MULTI" == 1 ]]; then
    pids=()
    ./crawl --folder "$FOLDER0" --seed "$SEED0" --number "$NUMBER" --machine 0 --hosts "$HOSTS0" --banned "$BANNED" > /mnt/test-498/working0/crawler_output0.txt 2>&1 & pids+=($!)
    ./crawl --folder "$FOLDER1" --seed "$SEED1" --number "$NUMBER" --machine 1 --hosts "$HOSTS1" --banned "$BANNED" > /mnt/test-498/working1/crawler_output1.txt 2>&1 & pids+=($!)
    ./crawl --folder "$FOLDER2" --seed "$SEED2" --number "$NUMBER" --machine 2 --hosts "$HOSTS2" --banned "$BANNED" > /mnt/test-498/working2/crawler_output2.txt 2>&1 & pids+=($!)
    ./crawl --folder "$FOLDER3" --seed "$SEED3" --number "$NUMBER" --machine 3 --hosts "$HOSTS3" --banned "$BANNED" > /mnt/test-498/working3/crawler_output3.txt 2>&1 & pids+=($!)
    ./crawl --folder "$FOLDER4" --seed "$SEED4" --number "$NUMBER" --machine 4 --hosts "$HOSTS4" --banned "$BANNED" > /mnt/test-498/working4/crawler_output4.txt 2>&1 & pids+=($!)
    ./crawl --folder "$FOLDER5" --seed "$SEED5" --number "$NUMBER" --machine 5 --hosts "$HOSTS5" --banned "$BANNED" > /mnt/test-498/working5/crawler_output5.txt 2>&1 & pids+=($!)

    all_ok=1
    for pid in "${pids[@]}"; do
        if ! wait "$pid"; then
            echo "process $pid exited with error code $?"
            all_ok=0
        fi
    done

    if [[ "$all_ok" == 0 ]]; then
        echo "one or more crawler processes failed"
        exit 1
    fi
else
    if [[ "$DEBUG" == 1 ]]; then
        ./crawl --folder "$FOLDER" --seed "$SEED" --number "$NUMBER" --machine 0 --hosts "$HOSTS" --banned "$BANNED" > ../crawler_output.txt 2>&1
    else
        ./crawl --folder "$FOLDER" --seed "$SEED" --number "$NUMBER" --machine 0 --hosts "$HOSTS" --banned "$BANNED" > ../crawler_output.txt 2>&1
    fi
fi