#pragma once

#include "HtmlParser.h"
#include "VectorLib.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

enum class TypeSpecificData {
    TITLE,
    BODY,
};

class PostingList {
  public:
    class WordInfo {
        TypeSpecificData type_specific_data;
        std::vector<int> positions_in_doc;
    };

    /**
     * @REQUIRES: document_id to be a valid, nonduplicate document id
     * @MODIFIES: document_ids
     * @EFFECT: adds document_id to the list of documents that contain this word
     */
    void add_document(uint32_t document_id);

    /**
     * @REQUIRES: document_id, position_in_doc to be a valid
     * @MODIFIES: word_info
     * @EFFECT: adds the position of the word in the document and the type specific data to the word
     * for this document_id
     */
    void add_word_info(uint32_t document_id, TypeSpecificData type_specific_data,
                       int position_in_doc);

  private:
    std::vector<uint32_t> document_ids;
    std::unordered_map<uint32_t, WordInfo> word_info; // document_id -> word info
};

// TODO: keep track of every word for now, but think about what unique set of words to track instead
class Indexer {
  public:
    /**
     * @REQUIRES: input to be HTML Parser Object and global document id
     * @MODIFIES: hash map storing links to html
     * @EFFECT: stores HTML of a link into our index
     */
    void build_index(HtmlParser &&parsed_object, uint32_t document_id);

    /**
     * @REQUIRES: input to be a valid file path on disk
     * @MODIFIES: disk containing this file, clears running_index
     * @EFFECTS: writes the index as a hashblob out to disk
     */
    void write(const std::filesystem::path &filepath);

  private:
    std::unordered_map<std::string, PostingList> running_index;
};
