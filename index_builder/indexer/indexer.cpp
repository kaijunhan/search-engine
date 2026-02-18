#include "indexer.h"
#include "Common.h"
#include "HashBlob.h"
#include "HashTable.h"

/**
 * @REQUIRES: document_id to be a valid document id
 * @MODIFIES: document_ids
 * @EFFECT: adds document_id to the list of documents that contain this word
 */
void PostingList::add_document(uint32_t document_id) { document_ids.push_back(document_id); }

/**
 * @REQUIRES: document_id, position_in_doc to be a valid
 * @MODIFIES: word_info
 * @EFFECT: adds the position of the word in the document and the type specific data to the word for
 * this document_id
 */
void PostingList::add_word_info(uint32_t document_id, TypeSpecificData type_specific_data,
                                int position_in_doc) {
    // TODO:
}

/**
 * @REQUIRES: input to be HTML Parser Object and global document id
 * @MODIFIES: hash map storing links to html
 * @EFFECT: stores HTML of a link into our index
 */
void Indexer::build_index(HtmlParser &&parsed_object, uint32_t document_id) {
    // TODO:
    //  for (auto word : parsed_object.titleWords) {
    //      running_index[word].add_document(document_id);
    //  }
    //  for (auto word : parsed_object.words) {
    //      running_index[word].add_document(document_id);
    //  }
}

/**
 * @REQUIRES: input to be a valid file path on disk
 * @MODIFIES: disk containing this file, clears running_index
 * @EFFECTS: writes the index as a hashblob out to disk
 */
void Indexer::write(const std::filesystem::path &filepath) {
    // TODO:
}