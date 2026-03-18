#pragma once

#include "GenericHashBlob.h"
#include "index_types.h"
#include "types.h"
#include "utf8.h"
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

class ISR;

class DictionaryView {
  private:
    const Self::GenericHashBlob *blob;

  public:
    DictionaryView() : blob(nullptr) {}
    DictionaryView(const Self::GenericHashBlob *ptr) : blob(ptr) {}
    ISR *openISR(const char *token);
    size_t getNumTokens();
    size_t getNumUniqueTokens();
    size_t getNumDocs();

    const Self::GenericHashBlob *getBlob() const { return blob; }
};

class PostingListView {
  public:
    virtual PostView *seek(WordPosition num);

    static PostingListView *ReadPostingList(const char *token, const DictionaryView &dict);

    // Zero-copy view members
    PostingList::DiskHeader header;
    const PostingList::Index::SkipNode *skip_nodes = nullptr;
    const Utf8 *posts_start = nullptr;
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
    PhraseISR(Self::vector<ISR*>& terms_in): terms(terms_in) {}
    PostView *NextWordView();
    PostView *Seek(WordPosition num);
  private:
    Self::vector<ISR*> terms;
    PhraseView curr_phrase;
};

class OrISR : public ISR {
  public:
    OrISR(Self::vector<ISR*>& terms_in): terms(terms_in) {}
    PostView *NextWordView();
    PostView *Seek(WordPosition num);
  private:
    Self::vector<ISR*> terms;
    int nearestTerm;
    WordPosition nearestStartLocation;
    WordPosition nearestEndLocation;
};

class AndISR : public ISR {
  public:
    AndISR(Self::vector<ISR*>& terms_in): terms(terms_in) {}
    PostView *NextWordView();
    PostView *Seek(WordPosition num);
  private:
    Self::vector<ISR*> terms;
    WordView nearestTerm;
    WordView farthestTerm;
};

class ContainerISR : public ISR {
  public:
    ISR *Contained;
    ISR *Excluded;
    uint32_t count_contained, count_excluded;
    ContainerISR(ISR* contained = nullptr, ISR* excluded = nullptr) : Contained(contained), Excluded(excluded) {}
    PostView *NextWordView();
    PostView *Seek(WordPosition num);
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