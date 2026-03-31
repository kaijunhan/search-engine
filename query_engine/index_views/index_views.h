#pragma once

#include "GenericHashBlob.h"
#include "base_types.h"
#include "index_types.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "types.h"
#include <cstddef>
#include <cstdint>
#include <optional>

class DictionaryView {
  public:
    DictionaryView(const uint8_t *buffer)
        : header(reinterpret_cast<const DictionaryDiskHeader *>(buffer)),
          end_doc_plv_start(buffer + sizeof(DictionaryDiskHeader)), inverted_index_blob(nullptr) {
        buffer += sizeof(DictionaryDiskHeader) + header->doc_end_posting_list_bytes;
        inverted_index_blob = reinterpret_cast<const Self::GenericHashBlob *>(buffer);
    }

    /*
    EFFECT: creates an ISR for the given token, set to the first occurrence of the token in the
    index, if it exists. Returns nullopt if not found
    */
    std::optional<WordISR> openISR(const char *token) const;
    DocEndISR openDocEndISR() const;

    // For the functions below: Used when determining the quality of a match between a query and a
    // document, we want to take into account the number of occurrences of the query in the
    // document. Used to decide which of the words in a query are more rare/important
    size_t getNumTokens();
    size_t getNumUniqueTokens();

  private:
    const DictionaryDiskHeader *header;
    const uint8_t *end_doc_plv_start;
    const Self::GenericHashBlob *inverted_index_blob;

    friend class IndexChunkView;
};

class LinksView {
  public:
    LinksView(const uint8_t *ptr);
    uint32_t getNumUrls() const;
    IndexedLinkView getUrl(uint32_t index) const;

  private:
    const uint8_t *file_start; // we keep file_start ptr and not link start since offsets are from
                               // the start of the file
    const uint32_t num_links;
    const Fileoffset *offsets;

    friend class IndexChunkView;
};

/**
Initialize this with the index chunk path
Used to interface with index chunk
*/
class IndexChunkView {
  public:
    IndexChunkView(const Self::string &filepath);
    const LinksView &getLinksView() const;
    const DictionaryView &getDictionaryView() const;
    ~IndexChunkView();

    IndexChunkView(IndexChunkView &&) = default;
    IndexChunkView &operator=(IndexChunkView &&) = default;

    // Explicitly delete copy
    IndexChunkView(const IndexChunkView &) = delete;
    IndexChunkView &operator=(const IndexChunkView &) = delete;

  private:
    Self::UniquePtr<LinksView> links;
    Self::UniquePtr<DictionaryView> dictionary;
    char *buffer;
    size_t filesize;
};