#pragma once

#include "Node.h"
#include "index_views.h"
#include "smart_ptr.h"
#include <cassert>

struct DocBoundaries {
    WordPosition start; // first word pos in document
    WordPosition stop;  // end doc token pos (1 past last word in document)
    DocBoundaries(WordPosition from, WordPosition to) : start(from), stop(to) {} // inclusive
    DocBoundaries() = default;
};

class ConstraintSolver {
  public:
    // Input: root node of compiled AST tree for query (ast_node), and a dictionary view for a index
    // chunk (dict)
    ConstraintSolver(const Constraint *ast_node, const DictionaryView &dict);

    // Input: DocBoundaries object to be overwritten
    // Modifies: fills doc object in with current document info
    // Returns: true if state is good, false if bad
    bool getCurrentDocument(DocBoundaries &doc);

    // Input: DocBoundaries object to be overwritten
    // Modifies: sets current_doc to be next document, valid to true if successful, and fills doc
    // object in with current document info Returns: true if successful, false if not
    bool getNextDocument(DocBoundaries &doc);

    ~ConstraintSolver() = default;

  private:
    Self::UniquePtr<ISR> root;
    Self::UniquePtr<EndDocISR> endDocISR;
    DocBoundaries current_doc;
    bool valid = false;

    // Updates internal state (valid and current_doc) to match state of root isr
    void setCurrentDocument();
};