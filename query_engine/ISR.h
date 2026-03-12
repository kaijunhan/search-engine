#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

using WordNumber = std::size_t;
using Fileoffset = std::size_t;

class LinkData; // TODO: expose to cmake

class WordView {};

class PostingListView {
  public:
    /**
     * EFFECT: return ptr to first post with word number >= <num>
     */
    virtual WordView *seek(WordNumber num);

  private:
};

class ISR {
  public:
    virtual WordView *getCurrentWordView();
    virtual WordView *NextWordView();
    virtual WordView *Seek(WordNumber num);
    virtual WordNumber getStartNumber();
    virtual WordNumber getEndNumber();
    virtual uint32_t getNumOccurrences();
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