# build release first
cmake --build build --config Release -j 4

ulimit -n 131070 # need at least 100k for connection cache of size 98k, if more epoll threads -> increase more

# run crawler in background
./build/crawl \
  --folder /mnt/test-498/working \
  --seed ./storage/seed_list.txt \
  --number 10000000 \
  --machine 0 \
  --hosts ./storage/hosts.txt \
  --banned ./storage/banned.txt \
  > output.txt 2>&1 &

CRAWLER_PID=$!
echo "Crawler PID: $CRAWLER_PID"

# record RSS every 2 seconds until crawler exits
while kill -0 $CRAWLER_PID 2>/dev/null; do
    echo "$(date +%s) $(ps -o rss= -p $CRAWLER_PID 2>/dev/null)" >> memory_log.txt
    sleep 2
done

echo "Crawler finished"