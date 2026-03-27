#pragma once

#include "Node.h"
#include "tokenstream.h"

class QueryCompiler {
  private:
    QueryCompiler(const Self::string &query);
    TokenStream stream;
    Constraint *FindConstraint();
    bool FindOrOp();
    BaseConstraint *FindBaseConstraint();
    bool FindAndOp();
    SimpleConstraint *FindSimpleConstraint();
    Phrase *FindPhrase();
    NestedConstraint *FindNestedConstraint();
    SearchWord *FindSearchWord();
    bool FindUnaryOp(UnaryOpType &type);
    bool FindNotOp();

  public:
    // Returns a string representation of the compiled AST for debugging purposes
    static Self::string stringAST(const Self::string &query);

    // Compiles query into AST and returns pointer to root node
    static std::optional<Self::UniquePtr<Constraint>> compileAST(const Self::string &query);

    // Compiles query into AST, creates an ISR tree for that using a particular DictionaryView, and
    // returns a pointer to root ISR
    static std::optional<Self::UniquePtr<ISR>> compileISR(const Self::string &query,
                                                          const DictionaryView &dict);
};