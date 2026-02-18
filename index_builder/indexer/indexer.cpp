#include "indexer.h"

/**
 * @REQUIRES: input to be HTML Parser Object and global document id
 * @MODIFIES: hash map storing links to html
 * @EFFECT: stores HTML of a link into our index
 */
void Indexer::build_index(HtmlParser &&parsed_object, uint32_t document_id) {
    //TODO:
    
}

/**
 * @REQUIRES: input to be a valid file path on disk
 * @MODIFIES: disk containing this file, clears running_index
 * @EFFECTS: writes the index as a hashblob out to disk
 */
void Indexer::write(std::string filepath) {
    //TODO:
}