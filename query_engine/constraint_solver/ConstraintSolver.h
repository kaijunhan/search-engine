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
#include "hashset.h"
#include <chrono>
#include "Common.h"

class ConstraintSolver {
  public:

    ConstraintSolver::ConstraintSolver(const Self::string &query, Self::SharedPtr<IndexChunkView> chunk,
                                   const Self::SharedPtr<QueryRanker> &ranker_in);

    ConstraintSolver(const Self::string &query, const Self::string &chunk_path, const Self::SharedPtr<QueryRanker>& ranker_in);
  
    size_t getLocalMatchCount() {return local_match_count;}

    size_t getTime() {return time;}
    
  private:
    // Modifies: changes internal state to point to next doc
    // Returns: returns current doc if it exists (before internal state was changed)
    Self::UniquePtr<PageObject> getNextDocument();

    void collectMatches(const MatchType mt);

    bool isValid() { return valid; }

    WordPosition start_pos;
    WordPosition stop_pos;
    WordPosition anchor_start_pos;
    WordPosition anchor_stop_pos;
    DocumentNumber doc_id;
    bool valid;
    
    Self::UniquePtr<ISR> root;
    Self::UniquePtr<DocEndISR> docEndISR;
    Self::UniquePtr<DocEndISR> docEndISR_anchor;
    Self::SharedPtr<IndexChunkView> index_view;

    Self::SharedPtr<QueryRanker> ranker;
    size_t local_match_count;
    double time; // in milliseconds

    MatchType match_type;

    Self::UniquePtr<Self::HashSet<DocumentNumber>> found_docs;

    Self::UniquePtr<Constraint> ast;

    // Updates internal state (valid and doc info) to match state of root isr
    void setCurrentDocument();
};