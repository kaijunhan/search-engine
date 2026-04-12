#!/bin/bash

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
echo -n "robots.txt fetched: "; grep -c "robots.txt fetched" "$OUTFILE"
echo -n "page fetched: "; grep -c "page fetched" "$OUTFILE"
echo -n "connections reused: "; grep -c "reused" "$OUTFILE"
echo -n "parsed: "; grep -c "links from html" "$OUTFILE"
echo -n "rejected html: "; grep -c "rejected html" "$OUTFILE"
echo -n "rate limited: "; grep -c "rate limited" "$OUTFILE"
echo -n "result queue: "; grep -c "result queue full" "$OUTFILE"
echo -n "remote inserts: "; grep -c "IPC worker thread" "$OUTFILE"
grep "total links" "$OUTFILE" | tail -1

for i in {0..23}; do
  echo -n "epoll tid=$i: "
  grep -c "\[EpollCrawler\]\[tid=$i\]" "$OUTFILE"
done

for i in {0..4}; do
  echo -n "tid=$i: "
  grep -c "\[thread $i\]" "$OUTFILE"
done