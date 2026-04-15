#pragma once

#include "GenericHashBlob.h"
#include "base_types.h"
#include "indexer.h"
#include "leaf_ISR.h"
#include "link_data.h"
#include "smart_ptr.h"
#include <cstddef>
#include <cstdint>
#include <optional>

class DictionaryViewWrapper {
  public:
    virtual Self::UniquePtr<WordISR> openISR(const char *token) const = 0;
    virtual Self::UniquePtr<DocEndISR> openDocEndISR() const = 0;
    virtual ~DictionaryViewWrapper() = default;
};

class DictionaryView : public DictionaryViewWrapper {
  public:
    DictionaryView(const Self::string &filepath);

    /*
    EFFECT: creates an ISR for the given token, set to the first occurrence of the token in the
    index, if it exists. Returns nullopt if not found
    */
    Self::UniquePtr<WordISR> openISR(const char *token) const override;
    Self::UniquePtr<DocEndISR> openDocEndISR() const override;

    // For the functions below: Used when determining the quality of a match between a query and a
    // document, we want to take into account the number of occurrences of the query in the
    // document. Used to decide which of the words in a query are more rare/important
    size_t getNumTokens() const;
    size_t getNumUniqueTokens() const;
    ~DictionaryView() override;

  private:
    const DictionaryDiskHeader *header;
    const uint8_t *end_doc_plv_start;
    const Self::GenericHashBlob *inverted_index_blob;

    friend class IndexChunkView;

    char *buffer;
    size_t filesize;
};

class AnchorView : public DictionaryViewWrapper {
  public:
    AnchorView(const Self::string &filepath);

    /*
    EFFECT: creates an ISR for the given token, set to the first occurrence of the token in the
    index, if it exists. Returns nullopt if not found
    */
    Self::UniquePtr<WordISR> openISR(const char *token) const override;
    Self::UniquePtr<DocEndISR> openDocEndISR() const override;

    // size_t getNumTokens();
    // size_t getNumUniqueTokens();
    ~AnchorView() override;

  private:
    const AnchorDictionaryDiskHeader *header;
    const uint8_t *end_doc_plv_start;
    const Self::GenericHashBlob *inverted_index_blob;

    friend class IndexChunkView;

    char *buffer;
    size_t filesize;
};

class LinksView {
  public:
    // NOTE: we use string_view here, but maybe string is better?
    struct TitleAndDesc {
        Self::vector<Self::string_view> title;
        Self::vector<Self::string_view> desc;
    };

    LinksView(const Self::string &filepath);
    uint32_t getNumUrls() const;
    IndexedLinkView getUrl(uint32_t index) const;

    TitleAndDesc getTitleAndDescription(uint32_t index) const;
    uint64_t getSummaryHash(uint32_t index) const;
    ~LinksView();

  private:
    char *file_start; // we keep file_start ptr and not link start since offsets are from
                      // the start of the file
    const char* file_end;
    uint32_t num_links;
    const LinkRange *offsets;

    friend class IndexChunkView;

    size_t filesize;
};

/**
Initialize this with the index chunk path
Used to interface with index chunk
*/
class IndexChunkView {
  public:
    IndexChunkView(const Self::string &dirpath);
    const LinksView &getLinksView() const;
    const DictionaryView &getDictionaryView() const;
    const AnchorView &getAnchorView() const;
    ~IndexChunkView() = default;

    IndexChunkView(IndexChunkView &&) = default;
    IndexChunkView &operator=(IndexChunkView &&) = default;

    // Explicitly delete copy
    IndexChunkView(const IndexChunkView &) = delete;
    IndexChunkView &operator=(const IndexChunkView &) = delete;

  private:
    Self::UniquePtr<LinksView> links;
    Self::UniquePtr<DictionaryView> dictionary;
    Self::UniquePtr<AnchorView> anchor_dict;
};