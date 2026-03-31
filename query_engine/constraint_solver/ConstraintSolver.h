#pragma once

#include "Node.h"
#include "QueryCompiler.h"
#include "index_views.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "shared_ptr.h"
#include "types.h"
#include <cassert>
#include <optional>
#include "PageObject.h"

class ConstraintSolver {
  public:
    // Input: root node of compiled AST tree for query (ast_node), and a dictionary view for a index
    // chunk (dict)
    ConstraintSolver(const Self::string &query, const Self::string &chunk_path);

    // Input: DocBoundaries object to be overwritten
    // Modifies: changes internal state to point to next doc
    // Returns: returns current doc if it exists (before internal state was changed)
    std::optional<Self::UniquePtr<PageObject>> getNextDocument();

    ~ConstraintSolver() = default;

    bool isValid() { return valid; }

  private:
    Self::UniquePtr<ISR> root;
    Self::UniquePtr<DocEndISR> docEndISR;
    Self::SharedPtr<IndexChunkView> index_view;
    Self::string index_view_path;
    WordPosition start_pos = 0;
    WordPosition stop_pos = 0;
    DocumentNumber doc_id = 0;
    bool valid = false;

    // Updates internal state (valid and doc info) to match state of root isr
    void setCurrentDocument();
};