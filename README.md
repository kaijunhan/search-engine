# Search Engine

A web search engine written in C++20. Crawls the web, builds an inverted index, and serves search queries over HTTP. Supports multi-machine crawling and distributed query sharding. Most standard library containers (`string`, `vector`, `hashmap`, etc.) are reimplemented from scratch under `common/`.

## Building

You'll need a C++20 compiler (GCC 12+ or Clang 15+), CMake 3.28+, OpenSSL dev libs, and zlib. `cxxopts` and `spdlog` are pulled automatically via FetchContent.

```bash
mkdir -p build && cd build
cmake -DCMAKE_BUILD_TYPE=Release ..
make -j$(nproc)
```

This gives you four binaries in `build/`:

- `crawl` — the web crawler
- `index` — the index builder
- `query` — the query/search server
- `crawl_tester` — crawler test harness

Debug builds (the default if you omit `-DCMAKE_BUILD_TYPE=Release`) turn on AddressSanitizer and verbose logging. Release compiles out debug logs and disables the sanitizer. If `tcmalloc` is installed on your system it gets linked automatically for better allocation performance.

## Usage

```bash
# crawl
./build/crawl -f <working_folder> -n <num_links> -m <machine_id> [-s <seed_list>] [-b <banned_domains>] [-H <hosts_file>]

# build index
./build/index -r <crawl_output_folder> -w <index_output_folder> -n <links_per_chunk> -c <max_chunks>

# serve queries
./build/query -p <port> -i <index_location> [-s <shards_file>] [--cli]
```

---

## Web Crawler

Epoll-based concurrent HTTP crawler. 24 epoll threads handle non-blocking fetches (up to 1024 connections each, with connection reuse), 5 worker threads parse HTML and extract links/text/metadata, and the main thread manages the URL frontier.

Discovered URLs get scored and bucketed into quality tiers (S/A/B/C/D) based on TLD, URL structure, and distance from seed. The frontier refills from higher tiers first. Robots.txt is fetched and cached before crawling any new host, with full spec support (wildcards, crawl-delay, sitemaps).

For multi-machine mode, pass `-H <hosts_file>`. Machines split hostnames by hash range and ship links to each other over TCP.

Output goes to `<working_folder>/crawler/bucket_<N>/pages/chunk_<M>.dat` as `DiskQueue` files.

---

## Index Builder

Reads the crawler's output and builds inverted index chunks across 8 parallel threads. Pages are filtered for English content and deduplicated at both the URL level (bloom filter) and content level (min-hash shingle cache).

Each chunk is a directory with three files: `links.dat` (URLs + precomputed static ranking data), `dict.dat` (inverted word index with delta-encoded posting lists), and `anchor_dict.dat` (anchor text index). Chunks are organized by the same quality tier system as the crawler.

---

## Query Engine

HTTP search server at `GET /search?q=<query>` with a web UI at the root. Also supports `--cli` for interactive terminal use.

The query language supports boolean OR/AND, phrase queries (`"like this"`), required/excluded terms (`+must -not`), and parentheses. Queries are compiled into an AST, then evaluated against index chunks in parallel using Index Stream Readers (ISRs).

Ranking combines three signals: a precomputed static page quality score, BM25, and a span/proximity score based on how close query terms appear in the document. Results come back as JSON.

With `--shards`, the server fans out queries to remote instances and merges results by score.

---

## Common Libraries

Custom implementations of standard containers and utilities under the `Self::` namespace — `string`, `vector`, `HashTable`, `HashSet`, `UniquePtr`, `SharedPtr`, `Mutex`, etc. Also includes a memory-mapped `DiskQueue`, `BloomFilter`, on-disk hash blob, variable-byte encoding, and a small NLP module (lemmatizer + stemmer).

## Configuration

Scoring weights are in `storage/weights` (`KEY = <float>`, one per line). Word list paths default to `../storage/` but can be overridden with `ENGLISH_WORDS_PATH`, `RESTRICTED_WORDS_PATH`, `STOPWORDS_PATH`, `WEIGHTS_PATH`.

## Tests

```bash
./run_tests.sh           # build + run all unit tests
./run_tests.sh -r        # force rebuild first
```

There are unit tests for most of the custom data structures (string, vector, hash table, bloom filter, disk queue, etc.), the robots.txt parser, index chunk writing/reading, posting list serialization, ISR correctness, and the query compiler + constraint solver. Integration tests:

```bash
./run_test_indexer.sh                      # end-to-end indexer pipeline
./run_test_constraint_solver_query.sh      # query compilation + search
```

## Scripts

- `run_crawler.sh` — build and run the crawler (use `-m` for multi-process)
- `crawl_together.sh` — interactive setup for production crawls (disk mount, hosts, ulimit, etc.)
- `run_indexer.sh` — build and run the indexer
- `run_query.sh` — build and run the query server
- `run_memory.sh` — run crawler with RSS memory monitoring
- `print_stats.sh` / `print_index_size.sh` — log parsing and index size reporting

## Project Layout

```
common/              shared data structures, threading, types
  bloom_filter/      disk_queue/        hashing_structures/
  circular_buffer/   linked_list/       lru_cache/
  multithreading/    pq_lib/            smart_ptr/
  string_lib/        utf_encoding/      vector_lib/

crawler/             web crawler
  frontier/          tiered disk-backed URL frontier
  parsers/           HTML and XML parsing
  epoll_crawler.*    epoll-based HTTP fetching
  workers.*          page processing threads
  IPC.*              multi-machine link distribution
  Robots.*           robots.txt parser
  checkpoint_manager.*  disk write management

index_builder/       inverted index construction
  indexer/           chunk writer, posting lists, content validation
  checkpoint_manager.*  tiered chunk coordination
  index_threads.*    indexer thread logic

query_engine/        search server
  compiler/          query string -> AST
  constraint_solver/ AST -> ISR tree evaluation
  index_views/       memory-mapped index readers + ISR hierarchy
  ranker/            BM25 + span scoring
  frontend/          HTML/CSS search UI

nlp_processor/       lemmatizer + stemmer
storage/             seed lists, word lists, weights, stopwords
tests/               unit + integration tests
```
