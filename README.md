# Search Engine Project

This project is a search engine implementation. It includes components for crawling, parsing HTML, and indexing data, as well as querying, ranking and a front end to interface with it

## Build Instructions

To build the project, follow these steps:

```bash
pwd # ./search-engine <- ensure you are in the root
mkdir build
cd build
cmake ..
make
```

## Running the Executable
### Automatically
In the root of the project is a `run.sh` file. Enable permissions then run it. You may pass optional arguments but it is not needed
```bash
pwd #./search-engine
chmod +x run.sh
./run.sh # optional: --folder <path to init frontier> --seed <path to seed list>
```

### Manually
After building the project, first initialize a frontier. This is an on-disk data structure storing next links to crawl. The binary expects the following arguments:
- `<folder>`: Where on disk to store frontier files
- `<seed>`: .txt file of seed list

```bash
pwd # ./search-engine/build <- ensure you are in the build directory
./frontier_queue_init --folder "$FOLDER" --seed "$SEED"
```

Then, you can run the `index` binary. The binary expects the following arguments:
- `<TODO>`: TODO

Example:
```bash
pwd # ./search-engine/build <- ensure you are in the build directory
./index <TODO> 
```


## Project Structure

- **index_builder/**: Main entry point for building the index
    - **crawler/**: Contains the code for web crawling.
    - **html-parser/**: Handles parsing of HTML content.
    - **indexer/**: Manages indexing of crawled data.
- **query_engine/**: Main entry point for running queries
    - **ISR/**: Contains code for index stream readers
    - **compiler/**: Compiles query into tree of ISRs
- **storage/**: Artifacts like URLs or inverted-index go here
