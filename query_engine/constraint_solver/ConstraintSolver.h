#pragma once

#include "Node.h"
#include "QueryCompiler.h"
#include "index_views.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "types.h"
#include <cassert>
#include <optional>

class ConstraintSolver {
  public:
    // Input: root node of compiled AST tree for query (ast_node), and a dictionary view for a index
    // chunk (dict)
    ConstraintSolver(const Self::string &query, IndexChunkView &&index_chunk);

    // Input: DocBoundaries object to be overwritten
    // Modifies: changes internal state to point to next doc
    // Returns: returns current doc if it exists (before internal state was changed)
    std::optional<IndexedLinkView> getNextDocument();

    ~ConstraintSolver() = default;

    bool isValid() { return valid; }

  private:
    Self::UniquePtr<ISR> root;
    Self::UniquePtr<EndDocISR> endDocISR;
    IndexChunkView index_view;
    WordPosition start_pos = 0;
    WordPosition stop_pos = 0;
    DocumentNumber doc_id = 0;
    bool valid = false;

    // Updates internal state (valid and doc info) to match state of root isr
    void setCurrentDocument();
};