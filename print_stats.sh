#!/bin/bash
echo -n "start time: "; head -1 output.txt | grep -o '\[[0-9]\{2\}:[0-9]\{2\}:[0-9]\{2\}\.[0-9]\{3\}\]'
echo -n "robots.txt fetched: "; grep -c "robots.txt fetched" output.txt
echo -n "page fetched: "; grep -c "page fetched" output.txt
echo -n "connections reused: "; grep -c "reused" output.txt
echo -n "parsed: "; grep -c "parsed " output.txt
echo -n "rejected html: "; grep -c "rejected html" output.txt
echo -n "rate limited: "; grep -c "rate limited" output.txt
echo -n "result queue: "; grep -c "result queue full" output.txt
grep "total links" output.txt | tail -1

for i in {0..23}; do
  echo -n "epoll tid=$i: "
  grep -c "\[EpollCrawler\]\[tid=$i\]" output.txt
done

for i in {0..7}; do
  echo -n "tid=$i: "
  grep -c "\[thread $i\]" output.txt
done