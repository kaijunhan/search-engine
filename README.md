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

**Binary:** `build/crawl`

```
./crawl -f <working_folder> -n <num_links> -m <machine_id> [-s <seed_list>] [-b <banned_domains>] [-H <hosts_file>]
```

The crawler is built around Linux `epoll` for non-blocking HTTP. 24 epoll threads each manage up to 1024 in-flight connections simultaneously — handling DNS, TCP connect, TLS, request/response, the whole lifecycle. There's connection reuse so we're not doing a fresh handshake for every page on the same host.

5 worker threads sit behind the epoll threads and handle the actual parsing: they pull fetched pages off a shared queue, run them through `HtmlParser` to extract text/links/titles/metadata, compute min-hash shingles for near-duplicate detection, and write everything to disk via `CheckpointManager`.

The main thread's job is to keep the epoll threads fed. It pulls batches of URLs from the frontier (a tiered, disk-backed priority queue) and distributes them into 512 hostname-hashed selection queues. This ensures polite crawling — only one connection per host at a time across all threads.

### URL Prioritization

Discovered URLs get scored and bucketed into tiers (S/A/B/C/D) based on TLD quality (`.gov`/`.edu` score highest), URL structure (shorter and cleaner is better), and how many hops they are from the seed list. When refilling the frontier, we pull from tiers in a weighted ratio: 35% S, 25% A, 20% B, 15% C, 5% D. This keeps the crawler focused on likely-good content without completely ignoring the long tail.

### Robots.txt

Before crawling any new host, we fetch and parse its `robots.txt`. The parser handles the full spec — wildcards, `Allow`/`Disallow` precedence, `Crawl-delay`, `Sitemap` directives. Results are cached in a shared LRU. While a robots.txt fetch is in progress, URLs for that host queue up (capped at 512) rather than getting dropped.

### Multi-Machine Crawling

Pass `-H <hosts_file>` to enable distributed mode. Each machine owns a hash range over hostnames. When a worker discovers a link that belongs to a different machine, it gets batched and shipped over TCP via `IPCWorker` (also epoll-based). The hosts file format is `<ip>:<start_port>:<end_port>`, one machine per line.

### Output

Crawled pages land in `<working_folder>/crawler/bucket_<N>/pages/chunk_<M>.dat` as serialized `DiskQueue` files. Each entry contains the URL, metadata (seed distance, robots/sitemap flags), page title, description, outgoing links with anchor text, body words, header tags, gzip size, and shingle hashes.

---

## Index Builder

**Binary:** `build/index`

```
./index -r <crawl_output_folder> -w <index_output_folder> -n <links_per_chunk> -c <max_chunks>
```

The indexer reads the crawler's disk queue output and builds inverted index chunks. 8 threads run in parallel, each reading from one of 8 disk buckets. Pages go through `SafeParser` first, which filters out non-English content (needs ≥50% English words), strips non-ASCII, decodes HTML entities, and rejects unsafe content.

Deduplication happens at two levels: a bloom filter catches duplicate URLs, and an LRU shingle cache (1M capacity) catches near-duplicate page content using the min-hash shingles computed during crawling.

Each chunk gets written as a directory with three files:

- **`links.dat`** — URL store. Magic number header, followed by an offset table, then the actual entries: each one has a `StaticRankingData` blob (precomputed page quality score), the URL, title text, and description.
- **`dict.dat`** — The inverted word index. A hash table mapping words to posting lists. Posting lists are delta-encoded with UTF-8 variable-byte encoding and have skip nodes every 128 entries for fast seeking. Also includes a `DocEndPostingList` that marks document boundaries.
- **`anchor_dict.dat`** — Same idea but for anchor text, with log-frequency weighted counts.

Chunks are organized by tier (S/A/B/C/D), same as the crawler's quality tiers, so higher-quality pages end up in their own chunks:

```
<index_folder>/S_tier/0/  {links.dat, dict.dat, anchor_dict.dat}
<index_folder>/A_tier/0/  ...
```

---

## Query Engine

**Binary:** `build/query`

```
./query -p <port> -i <index_location> [-s <shards_file>] [--cli]
```

Starts an HTTP server that handles search requests at `GET /search?q=<query>`. Also serves a web UI at the root path. Pass `--cli` if you just want an interactive terminal interface instead.

### How a Query Gets Processed

1. **Compilation** — `QueryCompiler` is a recursive descent parser that turns the query string into an AST. The query language supports boolean operators (`|` for OR, implicit AND or `&`), phrase queries (`"like this"`), required/excluded terms (`+must -not`), and parenthesized grouping.

2. **Constraint solving** — The AST gets turned into a tree of Index Stream Readers (ISRs) and evaluated against each loaded index chunk. Up to 16 worker threads process chunks in parallel. ISR types include `WordISR` (iterates a posting list), `PhraseISR` (consecutive positions), `AndISR` (intersection), `OrISR` (union), and `ContainerISR` (handles excluded terms). Each ISR supports `seek()`, `next()`, and `nearest()` with skip-node acceleration. The solver checks four match spaces per chunk: body text, anchor text, titles, and URLs.

3. **Ranking** — 8 ranker threads score matched documents. The final score is a weighted combination of three signals:
   - *Static score*: precomputed page quality from metadata (seed distance, link count, title/description length, shingle uniqueness, compression ratio, etc.)
   - *BM25*: standard term frequency × inverse document frequency
   - *Span score*: how close together the query terms appear — exact phrase matches score highest, then in-order matches, then short/long spans. Separate weights for body/title/anchor/URL matches, plus a bonus for terms appearing near the top of the page.

   The ranker keeps a top-K priority queue (default K=100) and has a 1-second time limit so queries don't hang on huge indexes.

4. **Response** — Results come back as JSON with URLs, titles, descriptions, and scores.

### Distributed Sharding

With `--shards`, the server fans out queries to remote instances listed in the shards file (one `host:port` per line). It queries them in parallel via `EpollShardCoordinator`, then merges remote results with local ones by score.

---

## Common Libraries

Everything under `common/` is custom — no STL containers. The `Self::` namespace has implementations of `string`, `vector`, `HashTable`, `HashSet`, `UniquePtr`, `SharedPtr`, `Mutex`, `CV`, `LockGuard`, a priority queue, and more.

A few worth calling out:
- `DiskQueue` — memory-mapped persistent FIFO, used heavily by both the crawler (output) and indexer (input). Chunked files on disk, survives restarts.
- `BloomFilter` — double-hashing bloom filter with disk serialization, used for URL dedup.
- `GenericHashBlob` — on-disk hash table format used for the inverted index dictionaries.
- `utf8` — variable-byte integer encoding, used for delta-compressed posting lists.

`types.h` defines the core types: `WordPosition`, `Fileoffset`, `DocumentNumber`, `ParsedUrl`, tier enums, and token type markers (`#` for URLs, `@` for titles, `$` for anchor text, `%` for end-of-doc).

There's also a small NLP module (`nlp_processor/`) with a lemmatizer (~42K word pairs loaded into a compact hash table) and a basic suffix-stripping stemmer.

## Configuration

Scoring weights live in `storage/weights` and get loaded at runtime. Format is `KEY = <float>`, one per line — covers BM25 parameters, span match weights, URL scoring weights, etc.

Dictionary and word list paths default to `../storage/` relative to the binary but can be overridden with env vars: `ENGLISH_WORDS_PATH`, `RESTRICTED_WORDS_PATH`, `STOPWORDS_PATH`, `WEIGHTS_PATH`.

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
