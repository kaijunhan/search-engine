#include "HtmlParser.h"
#include "HashTable.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// doc number, position in doc?, frequency of word in the doc?, other metadata?, type specefic data
// (e.g. title, body)?
class PostingList {
    std::vector<uint32_t> document_ids;
    std::unordered_map<int, std::vector<int>> positions_in_doc;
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
    void write(std::string filepath);

  private:
    std::unordered_map<std::string, PostingList> running_index;
};