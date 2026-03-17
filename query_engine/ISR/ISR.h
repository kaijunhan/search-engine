#pragma once

#include <cstddef>
#include <cstdint>
#include "StringLib.h"
#include "types.h"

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
    virtual WordPosition getStartLocation() const {return 0;};
    virtual WordPosition getEndLocation() const {return 0;};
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

class PostingListView {
  public:
    virtual PostView *seek(WordPosition num) {return nullptr;};
};

class WordPostingListView : public PostingListView {
  public:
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
    virtual PostView *getCurrentWordView(){return nullptr;}
    virtual PostView *NextWordView(){return nullptr;}
    virtual PostView *Seek(WordPosition num){return nullptr;}
    virtual WordPosition getStartNumber(){return 0;}
    virtual WordPosition getEndNumber(){return 0;}
    virtual uint32_t getNumOccurrences(){return 0;}
};

class WordISR : public ISR {
  public:
    WordISR(Self::string s): word(s) {}
  private:
    WordView curr_word;
    Self::string word;
};

class PhraseISR : public ISR {
  public:
    PhraseISR(ISR* left, ISR* right) : left(left), right(right) {}
  private:
    ISR* left;
    ISR* right;
    PhraseView curr_phrase;
};

class OrISR : public ISR {
  public:
    OrISR(ISR* left, ISR* right) : left(left), right(right) {}
  private:
    ISR* left;
    ISR* right;
    WordView nearestTerm;

};

class AndISR : public ISR {
  public:
    AndISR(ISR* left, ISR* right) : left(left), right(right) {}
  private:
    ISR* left;
    ISR* right;
    WordView nearestTerm;
    WordView farthestTerm;
};

class ContainerISR : public ISR {
  public:
    ISR *Contained, *Excluded;
    uint32_t count_contained, count_excluded;
    ContainerISR(ISR* contained = nullptr, ISR* excluded = nullptr) : Contained(contained), Excluded(excluded) {}
  private:
    WordView nearestTerm;
    WordView farthestTerm;
};

class DictionaryView {
  public:
    DictionaryView(const uint8_t *ptr);
    ISR *openISR(const char *token);
    size_t getNumTokens();
    size_t getNumUniqueTokens();
    size_t getNumDocs();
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
    IndexChunkView(const std::string &filepath);
    const LinksView &getLinksView();
    const DictionaryView &getDictionaryView();

  private:
    LinksView links;
    DictionaryView dictionary;
};