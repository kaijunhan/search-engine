#!/bin/bash

WRITE_PATH="${2:-/mnt/data1/subdata/index/B_tier/0}"

echo ""
echo "=== WRITE FOLDER: $WRITE_PATH ==="
echo "Size: $(du -sh "$WRITE_PATH" | cut -f1)"
echo ""
for f in "$WRITE_PATH"/*; do
  echo "--- $f ---"
  echo "Size: $(stat --format="%s" "$f" | numfmt --to=iec)  Modified: $(stat --format="%y" "$f")  Access: $(stat --format="%x" "$f")"
done