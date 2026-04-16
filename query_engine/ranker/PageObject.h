#pragma once

#include "types.h"
#include <VectorLib.h>
#include <index_views.h>
#include <shared_ptr.h>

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
    WordPosition anchor_doc_start;
    WordPosition anchor_doc_end;
    DocumentNumber doc_id;
    Self::SharedPtr<IndexChunkView> index;

    MatchType match_type;

    float calculate_span_score(const Self::string &query) const;
    float calculate_static_score() const;
    float calculate_BM25_score(const Self::string &query) const;

    friend class SpanFinder;

    struct SpanCounts {
      SpanCounts(const uint32_t query_len, const uint32_t doc_len): query_len(query_len), doc_len(doc_len){}
      const uint32_t query_len;
      const uint32_t doc_len;

      uint32_t span_count_exact = 0;
      uint32_t span_count_inorder = 0;
      uint32_t span_count_neartop = 0;

      uint32_t span_count_short = 0;
      uint32_t sum_distances_short = 0;
      uint32_t span_count_long = 0;
      uint32_t sum_distances_long = 0;

      float get_score(){
        if (!doc_len){
          return 0;
        }

        float avg_short_span_dist = span_count_short ? (float)sum_distances_short/(float)span_count_short : 0;
        float short_span_multiplier = avg_short_span_dist ? (float)query_len/avg_short_span_dist : 0;
        float short_span_score = short_span_multiplier*(float)span_count_short/(float)doc_len;

        float avg_long_span_dist = span_count_long ? (float)sum_distances_long/(float)span_count_long : 0;
        float long_span_multiplier = avg_long_span_dist ? (float)query_len/avg_long_span_dist : 0;
        float long_span_score = long_span_multiplier*(float)span_count_long/(float)doc_len;

        return EXACT_WEIGHT * span_count_exact + INORDER_WEIGHT * span_count_inorder +
          SHORT_WEIGHT * short_span_score + LONG_WEIGHT * long_span_score +
          NEARTOP_WEIGHT * span_count_neartop;
      }
    };

    class SpanFinder {
      public:
        SpanFinder(const Self::string &query, const PageObject* page, MatchType search_loc);
        SpanCounts get_counts() const;
        bool find_spans();
      
      private:
        bool valid;
        Self::vector<Self::string> words;
        Self::vector<Self::UniquePtr<WordISR>> isrs;
        ssize_t rarest_index;
        const MatchType search_loc;
        WordPosition start;
        WordPosition end;
        SpanCounts counts;

        // Moves isr of index idx to be as close as possible to isr of index rarest_index
        // Returns true if that pos exists and is on the page, false otherwise
        bool repositionISR(size_t idx);
    };

  public:
    PageObject(const Self::SharedPtr<IndexChunkView> &chunk_view, DocumentNumber doc_num,
               WordPosition start, WordPosition end, WordPosition anchor_start, WordPosition anchor_end, MatchType match_type_in)
        : index(chunk_view), doc_id(doc_num), doc_start(start), doc_end(end), match_type(match_type_in),
          anchor_doc_start(anchor_start), anchor_doc_end(anchor_end) {}

    float calculate_score(const Self::string &query) const;

    // Only guaranteed that the returned link data is valid while this PageObject is in scope
    IndexedLinkView get_link_data() const;
    LinksView::TitleAndDesc get_title_and_description() const;
    uint64_t get_title_hash() const;
};