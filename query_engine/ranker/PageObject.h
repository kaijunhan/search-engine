#include "types.h"
#include <VectorLib.h>
#include <index_views.h>

class PageObject {
  private:
    IndexChunkView index;
    IndexedLinkView link_view;

    WordPosition doc_start;
    WordPosition doc_end;

    // The scores can range from 1-100
    uint32_t static_score;
    uint32_t dynamic_score;

    uint32_t calculate_dynamic_score(const Self::string& query);
    uint32_t calculate_static_score();

  public:
    PageObject(IndexChunkView&& chunk_view, DocumentNumber doc_num, WordPosition start, WordPosition end)
        : index(std::move(chunk_view)), link_view(std::move(index.getLinksView().getUrl(doc_num))), 
          static_score(calculate_static_score()), doc_start(start), doc_end(end), dynamic_score(0) {}

    uint32_t calculate_score(const Self::string& query);

    uint32_t get_score();
};