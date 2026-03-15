#include "tokenstream.h"
#include "ISR.h"

class QueryParser {
public:
   Token *FindNextToken();
   Tuple *FindConstraint();
   bool FindOrOp();
   Tuple *FindBaseConstraint();
   bool FindAndOp();
   Tuple *FindSimpleConstraint();
   Tuple *FindPhrase();
   Tuple *FindNestedConstraint();
   Tuple *FindSearchWord();

   QueryParser(char *query);
};

class Tuple {
public:
   virtual ISR *Compile();
};

class Constraint : Tuple {
   ISR *Compile();
};