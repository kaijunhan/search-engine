#include "Node.h"
#include "tokenstream.h"

class QueryCompiler {
  private:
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
    QueryCompiler(const Self::string &query);
    static Self::string stringAST(const Self::string &query);
    static Constraint *compileAST(const Self::string &query);
    static ISR *compileISR(const Self::string &query, const DictionaryView &dict);
};