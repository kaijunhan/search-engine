#!/usr/bin/env bash
set -euo pipefail

# ── Configuration ──────────────────────────────────────────────
FOLDER_NAME="data1"
SUBFOLDER_NAME="subdata"

read -p "Connect to other hosts? [y/N]: " CONNECT_HOSTS
CONNECT_HOSTS=${CONNECT_HOSTS:-N}

read -p "Enter machine number [eg. 0-5]: " MACHINE_NUM
if [[ -z "$MACHINE_NUM" ]]; then
    echo "Error: Machine number is required."
    exit 1
fi

read -p "Enter ulimit [default: 300000]: " ULIMIT
ULIMIT=${ULIMIT:-300000}

read -p "Enter crawl number [default: 50000000]: " CRAWL_NUMBER
CRAWL_NUMBER=${CRAWL_NUMBER:-50000000}

read -p "Enter disk name [eg. sdb]: " DISK_NAME
DISK_NAME="sdb"
echo "Selected disk: $DISK_NAME"

MOUNT_POINT="/mnt/${FOLDER_NAME}"
DATA_DIR="${MOUNT_POINT}/${SUBFOLDER_NAME}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"

# ── Choose hosts file ─────────────────────────────────────────
if [[ "$CONNECT_HOSTS" =~ ^[Yy]$ ]]; then
    HOSTS_FILE="${SCRIPT_DIR}/storage/hosts.txt"
    echo "Using full hosts file: $HOSTS_FILE"
else
    HOSTS_FILE="${SCRIPT_DIR}/storage/hosts0.txt"
    echo "Using local-only hosts file: $HOSTS_FILE"
fi

if [[ ! -f "$HOSTS_FILE" ]]; then
    echo "Error: Hosts file $HOSTS_FILE does not exist."
    exit 1
fi

# ── Build the crawler ─────────────────────────────────────────
echo "Building crawler (Release)..."
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
cmake -DCMAKE_BUILD_TYPE=Release ..
JOBS=$(nproc 2>/dev/null || sysctl -n hw.ncpu)
make -j "$JOBS"

# ── Launch the crawl ──────────────────────────────────────────
ulimit -n $ULIMIT

echo "Starting crawl (machine ${MACHINE_NUM})..."
echo "Output → ${DATA_DIR}/output.txt"

nohup ./crawl \
    --folder "$DATA_DIR" \
    --seed "${SCRIPT_DIR}/storage/seed_list.txt" \
    --number $CRAWL_NUMBER \
    --machine "$MACHINE_NUM" \
    --hosts "$HOSTS_FILE" \
    --banned "${SCRIPT_DIR}/storage/banned.txt" \
    > "${DATA_DIR}/output.txt" 2>&1 &

echo "Crawl launched in background (PID $!)"