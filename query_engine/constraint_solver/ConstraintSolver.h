#pragma once

#include "Node.h"
#include "PageObject.h"
#include "QueryCompiler.h"
#include "index_views.h"
#include "leaf_ISR.h"
#include "shared_ptr.h"
#include "smart_ptr.h"
#include "types.h"
#include <cassert>
#include <optional>
#include "ranker.h"
#include <chrono>

class ConstraintSolver {
  public:
    ConstraintSolver(const Self::string &query, const Self::string &chunk_path, const Self::SharedPtr<QueryRanker>& ranker_in);
  
    size_t getLocalMatchCount() {return local_match_count;}

    size_t getTime() {return time;}
    
  private:
    // Input: DocBoundaries object to be overwritten
    // Modifies: changes internal state to point to next doc
    // Returns: returns current doc if it exists (before internal state was changed)
    Self::UniquePtr<PageObject> getNextDocument();

    bool isValid() { return valid; }

    WordPosition start_pos;
    WordPosition stop_pos;
    DocumentNumber doc_id;
    bool valid;
    
    Self::UniquePtr<ISR> root;
    Self::UniquePtr<DocEndISR> docEndISR;
    Self::SharedPtr<IndexChunkView> index_view;

    Self::SharedPtr<QueryRanker> ranker;
    size_t local_match_count;
    double time; // in milliseconds

    // Updates internal state (valid and doc info) to match state of root isr
    void setCurrentDocument();
};