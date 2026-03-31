#pragma once

#include "types.h"
#include <VectorLib.h>
#include <index_views.h>
#include <shared_ptr.h>

class PageObject {
  private:
    WordPosition doc_start;
    WordPosition doc_end;
    DocumentNumber doc_id;

    Self::SharedPtr<IndexChunkView> index;
    IndexedLinkView link_view;

    // The scores can range from 1-100
    uint32_t static_score;
    uint32_t dynamic_score;
    uint32_t score;

    uint32_t calculate_dynamic_score(const Self::string &query);
    uint32_t calculate_static_score();

  public:
    PageObject(const Self::SharedPtr<IndexChunkView> &chunk_view, DocumentNumber doc_num,
               WordPosition start, WordPosition end)
        : index(chunk_view), doc_id(doc_num), link_view(index->getLinksView().getUrl(doc_id)),
          static_score(calculate_static_score()), doc_start(start), doc_end(end), dynamic_score(0),
          score(0) {}

    uint32_t calculate_score(const Self::string &query);

    uint32_t get_score() { return score; }

    uint32_t get_static_score() { return static_score; }

    Self::string getLink() const { return link_view.getLink(); }
};