#pragma once

#include "HashTable.h"
#include "HtmlParser.h"
#include "index_types.h"
#include "../../common/hashing_structures/GenericHashBlob.h"
#include <string>
#include <vector>
#include <cstring>

// TODO: keep track of every word for now, but think about what unique set of words to track instead
class IndexChunkWriter {
  public:
    static constexpr uint32_t MAGIC_NUM = 0x0498EEC5;

    /**
     * MODIFIES: <inverted_word_index> and <urls>
     * EFFECT: stores HTML of a link into our index
     */
    void insert(HtmlParser &&parsed_object, LinkData &&url);

    /**
     * MODIFIES: all member variables, disk
     * EFFECTS: writes an index chunk to disk, resets variables for next chunk
     * NOTE: index chunk contains both urls and the inverted word index
     *
     disk layout:
     uint32_t num_link_data;
     Fileoffset offsets[num_link_data + 1] <- used to index to url links ith->offsets[i] offsets[i +
     1] char LinkData[offset[num_link_data]] <- urls laid out contiguously
     // start of dictionary
     size_t num_tokens
     size_t num_unique_tokens
     hash_blob inverted_word_index
     */
    void write(const std::string &filepath);

    IndexChunkWriter()
        : num_tokens(0), link_data_list(),
          inverted_word_index([](const std::string a, const std::string b) { return a == b; },
                              [](const std::string key) {
                                  uint64_t hash = 14695981039346656037ULL;
                                  for (char c : key) {
                                      hash ^= static_cast<uint64_t>(c);
                                      hash *= 1099511628211ULL;
                                  }
                                  return hash;
                              },
                              1024) {};

  private:
    std::size_t num_tokens;
    Self::vector<LinkData> link_data_list;
    Self::HashTable<std::string, PostingList> inverted_word_index;

    void writeUrls(const std::string &filepath);
};
