#pragma once

#include "GenericHashBlob.h"
#include "index_types.h"
#include "types.h"
#include "utf8.h"
#include <cstddef>
#include <cstdint>

// struct WordAttributes {
//     unsigned inURL : 1;
//     unsigned inTitle : 1;
//     unsigned inBody : 1;
// };

// struct DocumentAttributes {
//     unsigned document_length; // no clue
//     uint32_t num_links;
//     uint32_t links_away_from_seed_list;
//     string title;
// };

// typedef union Attributes {
//     WordAttributes Word;
//     DocumentAttributes Document;
// };

class LinkData; // TODO: expose to cmake

class PostView {
  public:
    virtual WordPosition getStartLocation() const;
    virtual WordPosition getEndLocation() const;
};

class WordView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }

  private:
    uint32_t pos;
};

class PhraseView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos_start; }
    WordPosition getEndLocation() const override { return pos_end; }

  private:
    uint32_t pos_start;
    uint32_t pos_end;
};

class ISR;

class DictionaryView {
  private:
    const Self::GenericHashBlob *blob;

  public:
    DictionaryView() : blob(nullptr) {}
    DictionaryView(const Self::GenericHashBlob *ptr) : blob(ptr) {}

    /*
    EFFECT: creates an ISR for the given token, set to the first occurrence of the token in the index, if it exists. Returns nullptr if token is not found.
    */
    ISR *openISR(const char *token);

    size_t getNumTokens();
    size_t getNumUniqueTokens();
    size_t getNumDocs();
    const Self::GenericHashBlob *getBlob() const { return blob; }
};

class PostingListView {
  public:
    virtual PostView *seek(WordPosition num);

    /*
    EFFECT: reads the posting list for the given token from the dictionary view and returns a zero-copy view into the posting list. Returns nullptr if token is not found.
    */
    static PostingListView *ReadPostingList(const char *token, const DictionaryView &dict);

    // Zero-copy view members
    PostingList::DiskHeader header;
    const PostingList::Index::SkipNode *skip_nodes = nullptr;
    const Utf8 *posts_start = nullptr;
};

class WordPostingListView : public PostingListView {
  public:
    WordPostingListView(PostingListView *input_view) {
        // Copy the base view's data into this view
        this->header = input_view->header;
        this->skip_nodes = input_view->skip_nodes;
        this->posts_start = input_view->posts_start;
    }

    WordView getCurrentWordView() {
        return word;
    }

    /**
     * EFFECT: return ptr to first post with word number >= <num>
     */
    PostView *seek(WordPosition num) override;

  private:
    WordView word;
};

class DocEndPostingListView : public PostingListView {
  public:
    PostView *seek(WordPosition num) override;
};

class ISR {
  public:
    virtual PostView *getCurrentWordView();
    virtual PostView *NextWordView();
    virtual PostView *Seek(WordPosition num);
    virtual WordPosition getStartNumber();
    virtual WordPosition getEndNumber();
    virtual uint32_t getNumOccurrences();
};

class WordISR : public ISR {
  public:
  WordISR(PostingListView *input_view) : curr_word(dynamic_cast<WordPostingListView*>(input_view)->getCurrentWordView()) {}

  private:
    WordView curr_word;
};

class PhraseISR : public ISR {
  public:
  private:
    PhraseView curr_phrase;
};

class OrISR : public ISR {
  public:
  private:
    WordView nearestTerm;
};

class AndISR : public ISR {
  public:
  private:
    WordView nearestTerm;
    WordView farthestTerm;
};

class ContainerISR : public ISR {
  public:
    ISR *Contained, *Excluded;
    uint32_t count_contained, count_excluded;

  private:
    WordView nearestTerm;
    WordView farthestTerm;
};

class LinksView {
  public:
    LinksView(const uint8_t *ptr);
    uint32_t getNumUrls();
    LinkData getUrl(uint32_t index);
};

/**
Initialize this with the index chunk path
Used to interface with index chunk
*/
class IndexChunkView {
  public:
    IndexChunkView(const Self::string &filepath);
    const LinksView &getLinksView();
    const DictionaryView &getDictionaryView();

  private:
    LinksView links;
    DictionaryView dictionary;
};