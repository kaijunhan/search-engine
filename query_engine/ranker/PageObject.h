#pragma once

#include "types.h"
#include <VectorLib.h>
#include <index_views.h>
#include <shared_ptr.h>

constexpr uint32_t MAX_SHORT = 2;
constexpr float MIN_NEAR_TOP = 0.25;

constexpr uint32_t EXACT_WEIGHT = 3;
constexpr uint32_t INORDER_WEIGHT = 3;
constexpr uint32_t SHORT_WEIGHT = 3;
constexpr uint32_t LONG_WEIGHT = 3;
constexpr uint32_t NEARTOP_WEIGHT = 3;
constexpr float BM25_WEIGHT = 3.0;

enum class MatchType: int {
  BODY = 0, 
  ANCHOR = 1, 
  TITLE = 2, 
  URL = 3
};

class PageObject {
  private:
    WordPosition doc_start;
    WordPosition doc_end;
    DocumentNumber doc_id;
    Self::SharedPtr<IndexChunkView> index;

    MatchType match_type;

    uint32_t calculate_dynamic_score(const Self::string &query) const;
    uint32_t calculate_static_score() const;
    float calculate_BM25_score(const Self::string &query) const;

  public:
    PageObject(const Self::SharedPtr<IndexChunkView> &chunk_view, DocumentNumber doc_num,
               WordPosition start, WordPosition end, MatchType match_type_in)
        : index(chunk_view), doc_id(doc_num), doc_start(start), doc_end(end), match_type(match_type_in) {}

    uint32_t calculate_score(const Self::string &query) const;

    // Only guaranteed that the returned link data is valid while this PageObject is in scope
    IndexedLinkView get_link_data() const;
    LinksView::TitleAndDesc get_title_and_description() const;
};