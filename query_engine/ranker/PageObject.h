#pragma once

#include "types.h"
#include <VectorLib.h>
#include <index_views.h>
#include <shared_ptr.h>

constexpr uint32_t MAX_SHORT = 3;
constexpr float MIN_NEAR_TOP = 0.25;

constexpr float EXACT_WEIGHT = 0.3;
constexpr float INORDER_WEIGHT = 0.25;
constexpr float SHORT_WEIGHT = 0.3;
constexpr float LONG_WEIGHT = 0.25;
constexpr float NEARTOP_WEIGHT = 0.3;

class PageObject {
  private:
    WordPosition doc_start;
    WordPosition doc_end;
    DocumentNumber doc_id;
    Self::SharedPtr<IndexChunkView> index;

    float calculate_dynamic_score(const Self::string &query) const;
    float calculate_static_score() const;
    float calculate_BM25_score(const Self::string &query) const;

  public:
    PageObject(const Self::SharedPtr<IndexChunkView> &chunk_view, DocumentNumber doc_num,
               WordPosition start, WordPosition end)
        : index(chunk_view), doc_id(doc_num), doc_start(start), doc_end(end) {}

    float calculate_score(const Self::string &query) const;

    // Only guaranteed that the returned link data is valid while this PageObject is in scope
    IndexedLinkView get_link_data() const;
};