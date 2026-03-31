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

class ConstraintSolver {
  public:
    ConstraintSolver(const Self::string &query, const Self::string &chunk_path);

    // Input: DocBoundaries object to be overwritten
    // Modifies: changes internal state to point to next doc
    // Returns: returns current doc if it exists (before internal state was changed)
    Self::UniquePtr<PageObject> getNextDocument();

    bool isValid() { return valid; }

  private:
    WordPosition start_pos;
    WordPosition stop_pos;
    DocumentNumber doc_id;
    bool valid;
    
    Self::UniquePtr<ISR> root;
    Self::UniquePtr<DocEndISR> docEndISR;
    Self::SharedPtr<IndexChunkView> index_view;

    // Updates internal state (valid and doc info) to match state of root isr
    void setCurrentDocument();
};