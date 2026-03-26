#pragma once

#include "GenericHashBlob.h"
#include "index_types.h"
#include "leaf_ISR.h"
#include "types.h"
#include <cstddef>
#include <cstdint>
#include <optional>

class DictionaryView {
  public:
    DictionaryView(const uint8_t *buffer)
        : header(reinterpret_cast<const DictionaryDiskHeader *>(buffer)),
          inverted_index_blob(nullptr) {
        buffer += sizeof(DictionaryDiskHeader);
        inverted_index_blob = reinterpret_cast<const Self::GenericHashBlob *>(buffer);
    }

    /*
    EFFECT: creates an ISR for the given token, set to the first occurrence of the token in the
    index, if it exists. Returns nullopt if not found
    */
    std::optional<WordISR> openISR(const char *token) const;
    EndDocISR openEndDocISR() const;

    // For the functions below: Used when determining the quality of a match between a query and a
    // document, we want to take into account the number of occurrences of the query in the
    // document. Used to decide which of the words in a query are more rare/important
    size_t getNumTokens();
    size_t getNumUniqueTokens();

  private:
    const DictionaryDiskHeader *header;
    const Self::GenericHashBlob *inverted_index_blob;

    /*
   EFFECT: reads the posting list for the given token from the dictionary view and returns a
   zero-copy view into the posting list. Returns nullptr if not found
   */
    std::optional<PostingListView> readPostingList(const char *token) const;
};

class LinksView {
  public:
    LinksView(const uint8_t *ptr);
    uint32_t getNumUrls();
    IndexedLinkView getUrl(uint32_t index);

  private:
    const uint8_t *start;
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