#include "tokenstream.h"
#include "compiler.h"

class QueryParser {
private:
   TokenStream stream;

public:
   Constraint *FindConstraint();
   bool FindOrOp();
   BaseConstraint *FindBaseConstraint();
   bool FindAndOp();
   SimpleConstraint *FindSimpleConstraint();
   Phrase *FindPhrase();
   NestedConstraint *FindNestedConstraint();
   SearchWord *FindSearchWord();
   UnaryOp* FindUnaryOp();
   bool FindNotOp();

   QueryParser(const Self::string& query);
};