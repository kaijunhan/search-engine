#include "types.h"
#include "vector_lib/VectorLib.h"

class PageObject {
  private:
    Self::string chunk_path;

    WordPosition doc_start;
    WordPosition doc_end;

    // The scores can range from 1-100
    uint32_t static_score;
    uint32_t dynamic_score;

    uint32_t calculate_dynamic_score(Self::string &query);

    uint32_t calculate_static_score(IndexedLink &static_information);

  public:
    PageObject(IndexedLink &static_information, Self::string &path)
        : static_score(calculate_static_score(static_information)), dynamic_score(0),
          chunk_path(path) {}

    uint32_t calculate_score(Self::string &query);

    uint32_t get_score() const;
};