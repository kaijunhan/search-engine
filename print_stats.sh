bash#!/bin/bash

if [ $# -ne 1 ]; then
  echo "Usage: $0 <output_file>"
  exit 1
fi

OUTFILE="$1"

if [ ! -f "$OUTFILE" ]; then
  echo "Error: $OUTFILE does not exist."
  exit 1
fi

echo -n "start time: "; head -1 "$OUTFILE" | grep -o '\[[0-9]\{2\}:[0-9]\{2\}:[0-9]\{2\}\.[0-9]\{3\}\]'
echo -n "robots.txt fetched: "; echo $(( $(grep -c "robots.txt fetched" "$OUTFILE") * 1000 ))
echo -n "page fetched: "; echo $(( $(grep -c "page fetched" "$OUTFILE") * 1000 ))
echo -n "parsed: "; echo $(( $(grep -c "links from html" "$OUTFILE") * 1000 ))
echo -n "rejected html: "; echo $(( $(grep -c "rejected html" "$OUTFILE") * 1000 ))
echo -n "rate limited: "; echo $(( $(grep -c "rate limited" "$OUTFILE") * 1000 ))
echo -n "result queue (drain): "; echo $(( $(grep -c "result queue full (drainPending)" "$OUTFILE") * 1000 ))
echo -n "result queue (push): "; echo $(( $(grep -c "result queue full (pushResult)" "$OUTFILE") * 1000 ))
echo -n "remote inserts: "; echo $(( $(grep -c "IPC worker thread" "$OUTFILE") * 1000 ))
grep "total links" "$OUTFILE" | tail -1