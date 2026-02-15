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

After building the project, you can run the `index` binary. The binary expects the following arguments:
- `<frontier>`: The initial set of URLs to crawl.
- `<urls>`: The file to store the crawled URLs.

Example:
```bash
pwd # ./search-engine/build <- ensure you are in the build directory
./index <frontier> <urls>
```

## Project Structure

- **index_builder/**: Main entry point for building the index
    - **crawler/**: Contains the code for web crawling.
    - **html-parser/**: Handles parsing of HTML content.
    - **indexer/**: Manages indexing of crawled data.
- **query_engine/**: Main entry point for running queries
    - **TBD**
- **storage/**: Artifacts like URLs or inverted-index go here


![Abhishek Dahad](misc.jpeg)
