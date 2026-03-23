#pragma once

#include "GenericHashBlob.h"
#include "index_types.h"
#include "types.h"
#include "utf8.h"
#include <cstddef>
#include "StringLib.h"

class PostView;
class WordView;
class PhraseView;
class PostingListView;
class WordPostingListView;
class WordISR;
class ISR;
class EndDocISR;
class LinkData;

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

class PostView {
  public:
    virtual WordPosition getStartLocation() const;
    virtual WordPosition getEndLocation() const;
};

class WordView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    WordView(WordPosition n): pos(n) {}
    void updatePost(WordPosition n) {pos = n;} 

  private:
    WordPosition pos;
};

class PhraseView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos_start; }
    WordPosition getEndLocation() const override { return pos_end; }
    PhraseView(uint32_t a, uint32_t b): pos_start(a), pos_end(b) {}

  private:
    uint32_t pos_start;
    uint32_t pos_end;
};

class DictionaryView {
  private:
    // blob points to the start of the dictionary section of the index chunk. Contains num tokens, num unique tokens, and the hash blob for the inverted index
    const Self::GenericHashBlob *blob; 

  public:
    DictionaryView() : blob(nullptr) {}
    DictionaryView(const Self::GenericHashBlob *ptr) : blob(ptr) {}

    /*
    EFFECT: creates an ISR for the given token, set to the first occurrence of the token in the index, if it exists. Returns nullptr if token is not found.
    */
    WordISR *openISR(const char *token) const;
    EndDocISR *openEndDocISR() const;

    // For the functions below: Used when determining the quality of a match between a query and a document, we want to take into account the number of occurrences of the query in the document. Used to decide which of the words in a query are more rare/important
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
    static PostingListView *readPostingList(const char *token, const DictionaryView &dict);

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

    WordView* getCurrent() { return word; }

    /**
     * EFFECT: return ptr to first post with word number >= <num>
     */
    WordView *seek(WordPosition num) override;

    WordView* next() { return seek(getStartLocation() + 1); }

    WordPosition getStartLocation() { return word->getStartLocation(); }
    WordPosition getEndLocation() { return word->getEndLocation(); }

  private:
    WordView* word = nullptr;
};

// class DocEndPostingListView : public PostingListView {
//   static PostingListView *readDocEndPostingList(const DictionaryView &dict){
//     char endDoc[1] = {(char)TokenType::EndOfDoc};
//     return readPostingList(endDoc, dict);
//   }
// };

// ISR for each token has to be able to report its current location and attributes, and needs a next() and seek() function. We also want a getStartNumber() and getEndNumber() function to know the range of word numbers that this ISR covers, and a getNumOccurrences() function to know how many times this token occurs (for scoring/ranking)
class ISR {
  public:
    virtual PostView *getCurrent() const = 0;
    virtual PostView *next() = 0;
    virtual PostView *seek(WordPosition num) = 0;
    virtual WordPosition getStartLocation() const = 0;
    virtual WordPosition getEndLocation() const = 0;
    // virtual uint32_t getNumOccurrences() = 0;
    virtual ~ISR() = default;
};

class WordISR : public ISR {
  public:
    WordISR(PostingListView *input_view) : posting_list(dynamic_cast<WordPostingListView*>(input_view)) {}
    // uint32_t getDocumentCount();

    WordView *getCurrent() const override { return posting_list->getCurrent(); }
    WordView *next() override { return posting_list->next(); }
    WordView *seek(WordPosition num) override { return posting_list->seek(num); }
    WordPosition getStartLocation() const override { return posting_list->getStartLocation(); }
    WordPosition getEndLocation() const override { return posting_list->getEndLocation(); }

  protected:
    // WordView curr_word;
    WordPostingListView* posting_list;
};

class EndDocISR : public WordISR {
  public:
    EndDocISR(PostingListView *input_view) : WordISR(input_view) {}
    unsigned getDocumentLength( );
    unsigned getTitleLength( );
    unsigned getUrlLength( );
};

class PhraseISR : public ISR {
  public:
    PhraseISR(Self::vector<ISR*>& terms_in): terms(terms_in){}
    PhraseView *next() override;
    PhraseView *seek(WordPosition num) override;
    PhraseView *getCurrent() const override;
    ~PhraseISR() override;
    WordPosition getStartLocation() const override { return nearestStartLocation; }
    WordPosition getEndLocation() const override { return nearestEndLocation; }
  private:
    Self::vector<ISR*> terms;
    WordPosition nearestStartLocation;
    WordPosition nearestEndLocation;
    PhraseView* currentPhraseView = nullptr;
    bool valid = false;
};

// An OrISR simply merge the streams. No need to pay attention to document boundaries
class OrISR : public ISR {
  public:
    OrISR(Self::vector<ISR*>& terms_in): terms(terms_in) {}
    PostView *next() override;
    PostView *seek(WordPosition num) override;
    PostView *getCurrent() const override;

    WordPosition getStartLocation() const override { return nearestStartLocation; }
    WordPosition getEndLocation() const override { return nearestEndLocation; }
    // seek past all ISRS to the first occurence just past the end of the current doc 
    //PostView *NextDocument() { return seek( DocumentEnd->GetEndLocation()+1); }
    ~OrISR() override;
  private:
    Self::vector<ISR*> terms;
    size_t nearestTermIndex;
    WordPosition nearestStartLocation;
    WordPosition nearestEndLocation;
    bool valid = false;
};

class AndISR : public ISR {
  public:
    AndISR(Self::vector<ISR*>& terms_in, const DictionaryView& dict): terms(terms_in) {
      documentEndISR = dict.openEndDocISR();
    }
    PostView *next() override { return seek( nearestTerm + 1 );}
    PostView *seek(WordPosition num) override;
    PostView *getCurrent() const override;
    WordPosition getStartLocation() const override { return nearestTerm; }
    WordPosition getEndLocation() const override { return farthestTerm; }
    ~AndISR() override;
  private:
    Self::vector<ISR*> terms;
    EndDocISR *documentEndISR;
    size_t nearestTermIndex;
    WordPosition nearestTerm;
    WordPosition farthestTerm;
    bool valid = false;
};

class ContainerISR : public ISR {
  public:
    ISR *Contained;
    ISR *Excluded;
    uint32_t count_contained, count_excluded;
    ContainerISR(ISR* contained = nullptr, ISR* excluded = nullptr) : Contained(contained), Excluded(excluded) {}
    PostView *next() override {return nullptr;}
    PostView *seek(WordPosition num) override {return nullptr;}
    PostView *getCurrent() const override {return nullptr;}
    WordPosition getStartLocation() const override { return nearestTerm; }
    WordPosition getEndLocation() const override { return farthestTerm; }
    ~ContainerISR() override = default;
  private:
    WordPosition nearestTerm;
    WordPosition farthestTerm;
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