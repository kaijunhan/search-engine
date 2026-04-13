FOLDER_NAME="data1"
SUBFOLDER_NAME="subdata"
MOUNT_POINT="/mnt/${FOLDER_NAME}"
DATA_DIR="${MOUNT_POINT}/${SUBFOLDER_NAME}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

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

# ── Format and mount the disk ────────────────────────────────
echo "Creating mount point at ${MOUNT_POINT}..."
sudo mkdir -p "$MOUNT_POINT"

echo "Formatting linux disk..."
sudo mkfs.ext4 $DISK_NAME

echo "Mounting ${DISK_NAME} → ${MOUNT_POINT}..."
sudo mount "$DISK_NAME" "$MOUNT_POINT"

echo "Setting ownership to ${USER}..."
sudo chown -R "$USER:$USER" "$MOUNT_POINT"

echo "Creating data directory at ${DATA_DIR}..."
mkdir -p "$DATA_DIR"