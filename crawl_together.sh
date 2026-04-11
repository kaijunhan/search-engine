#!/usr/bin/env bash
set -euo pipefail

# ── Configuration ──────────────────────────────────────────────
FOLDER_NAME="crawl_data"
SUBFOLDER_NAME="sub_crawl_data"
read -p "Enter machine number [0-5]: " MACHINE_NUM
if [[ -z "$MACHINE_NUM" ]]; then
    echo "Error: Machine number is required."
    exit 1
fi

read -p "Enter ulimit [eg. 170000]: " ULIMIT
ULIMIT=${ULIMIT:-170000}

read -p "Enter crawl number [eg. 50000000]: " CRAWL_NUMBER
CRAWL_NUMBER=${CRAWL_NUMBER:-50000000}

# ── Auto-detect the unformatted/unmounted disk ────────────────
# Show available disks for reference
echo "=== Available block devices ==="
lsblk -dpno NAME,SIZE,TYPE,MOUNTPOINT | grep "disk"
echo "================================"

# Find the first disk that is NOT mounted anywhere (skip the boot/OS disk)
DISK_NAME=""
while read -r dev; do
    # Skip if any partition of this disk is mounted
    if lsblk -no MOUNTPOINT "$dev" 2>/dev/null | grep -q '/'; then
        continue
    fi
    DISK_NAME="$dev"
    break
done < <(lsblk -dpno NAME,TYPE | awk '$2=="disk"{print $1}')

if [ -z "$DISK_NAME" ]; then
    echo "ERROR: No unmounted disk found. Please attach a data disk and try again."
    echo "If you want to use a specific disk, set DISK_NAME manually:"
    echo "  DISK_NAME=/dev/sdX $0 $MACHINE_NUM"
    exit 1
fi

echo "Selected disk: $DISK_NAME"

MOUNT_POINT="/mnt/${FOLDER_NAME}"
DATA_DIR="${MOUNT_POINT}/${SUBFOLDER_NAME}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"

# ── Format and mount the disk ────────────────────────────────
echo "Formatting ${DISK_NAME} as ext4..."
sudo mkfs.ext4 -F "$DISK_NAME"

echo "Creating mount point at ${MOUNT_POINT}..."
sudo mkdir -p "$MOUNT_POINT"

echo "Mounting ${DISK_NAME} → ${MOUNT_POINT}..."
sudo mount "$DISK_NAME" "$MOUNT_POINT"

echo "Setting ownership to ${USER}..."
sudo chown -R "$USER:$USER" "$MOUNT_POINT"

echo "Creating data directory at ${DATA_DIR}..."
mkdir -p "$DATA_DIR"

# ── Build the crawler ─────────────────────────────────────────
echo "Building crawler (Release)..."
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
cmake -DCMAKE_BUILD_TYPE=Release ..
make -j "$(nproc 2>/dev/null || sysctl -n hw.ncpu)"

# ── Launch the crawl ──────────────────────────────────────────
ulimit -n $ULIMIT

echo "Starting crawl (machine ${MACHINE_NUM})..."
echo "Output → ${DATA_DIR}/output.txt"

nohup ./crawl \
    --folder "$DATA_DIR" \
    --seed "${SCRIPT_DIR}/storage/seed_list.txt" \
    --number $CRAWL_NUMBER \
    --machine "$MACHINE_NUM" \
    --hosts "${SCRIPT_DIR}/storage/hosts.txt" \
    --banned "${SCRIPT_DIR}/storage/banned.txt" \
    > "${DATA_DIR}/output.txt" 2>&1 &

echo "Crawl launched in background (PID $!)"
