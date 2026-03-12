#pragma once

#include "HtmlParser.h"
#include "index_types.h"
#include <string>
#include <unordered_map>


// TODO: keep track of every word for now, but think about what unique set of words to track instead
class IndexChunkWriter {
  public:
    /**
     * MODIFIES: <inverted_word_index> and <urls>
     * EFFECT: stores HTML of a link into our index
     */
    void insert(HtmlParser &&parsed_object, std::string &&url);

    /**
     * MODIFIES: all member variables, disk
     * EFFECTS: writes an index chunk to disk, resets variables for next chunk
     * NOTE: index chunk contains both urls and the inverted word index
     *
     disk layout:
     uint32_t num_urls;
     uint32_t offsets[num_urls + 1] <- used to index to url links ith->offsets[i] offsets[i + 1]
     char urls[offset[num_urls]] <- urls laid out contiguously
     // start of dictionary
     size_t num_tokens
     size_t num_unique_tokens
     hash_blob inverted_word_index
     */
    void write(const std::string &folder_path);

    IndexChunkWriter() : num_tokens(0), num_unique_tokens(0), urls(), inverted_word_index() {};

  private:
    size_t num_tokens;
    size_t num_unique_tokens;
    std::vector<std::string> urls;
    std::unordered_map<std::string, PostingList> inverted_word_index;
};

