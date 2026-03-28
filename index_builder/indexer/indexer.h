#pragma once

#include "HashTable.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "index_types.h"
#include <cstdint>
#include <cstring>

class IndexChunkWriter {
  public:
    static constexpr uint32_t MAGIC_NUM = 0x0498EEC5;

    /**
     * REQUIRES: parsed_object is valid
     * MODIFIES: <inverted_word_index> and <discovered_link>
     * EFFECT: stores HTML of a link into our index
     * RETURNS: true if successfully inserted
     */
    bool insert(HtmlParser &&parsed_object, DiscoveredLink &&discovered_link);

    /**
     * MODIFIES: all member variables, disk
     * EFFECTS: writes an index chunk to disk, resets variables for next chunk
     * NOTE: index chunk contains both urls and the inverted word index
     *
      --- DISK LAYOUT ---
     uint32_t num_link_data;               // number of links in this chunk
     Fileoffset offsets[num_link_data + 1] <- used to index
     IndexedLink[offset[num_link_data]] <- Static rank data and urls laid out contiguously
     // start of dictionary
     DictionaryDiskHeader info
     EndDocPostingList doc_ends
     generic hash_blob inverted_word_index
     */
    void write(const Self::string &filepath);

    IndexChunkWriter(uint32_t expected_num_links_per_chunk);

  private:
    std::size_t num_tokens;
    Self::vector<IndexedLink> indexed_links;
    Self::HashTable<Self::string, PostingList> inverted_word_index;
    EndDocPostingList doc_ends;

    // just to rep end_token in a string
    static inline const Self::string end_token =
        Self::string(1, static_cast<char>(TokenType::EndOfDoc));
    static inline const Self::string title_token =
        Self::string(1, static_cast<char>(TokenType::Title));
    static inline const uint32_t average_num_unique_words_per_page = 1024;
    static inline const double hashtable_load_factor = 1.5;
};
