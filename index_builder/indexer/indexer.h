#pragma once

#include "GenericHashBlob.h"
#include "HashTable.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "index_types.h"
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
      --- DISK LAYOUT ---
     uint32_t num_link_data;               // number of links in this chunk
     Fileoffset offsets[num_link_data + 1] <- used to index to url links ith->offsets[i] offsets[i +
     1] char LinkData[offset[num_link_data]] <- urls laid out contiguously
     WordPosition doc_ends[num_docs];         // array of word positions marking document ends
     // start of dictionary
     size_t num_docs                   // yes we have num_link_data and num_docs is redundant but makes it easier to read off the disk
     size_t num_tokens
     size_t num_unique_tokens
     hash_blob inverted_word_index
     */
    void write(const Self::string &filepath);

    IndexChunkWriter()
        : num_tokens(0), link_data_list(),
          inverted_word_index([](const Self::string &a, const Self::string &b) { return a == b; },
                              [](const Self::string &key) { return key.hash(); }, 1024) {};

  private:
    std::size_t num_tokens;
    Self::vector<LinkData> link_data_list;
    Self::vector<WordPosition> doc_ends;
    Self::HashTable<Self::string, PostingList> inverted_word_index;

    void writeUrls(const Self::string &filepath);
};
