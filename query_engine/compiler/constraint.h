#include "tokenstream.h"

class Tuple {
public:
   Tuple     *Next;
   TokenType Operation;

   virtual int Eval( );
   Tuple( );
   virtual ~Tuple( );
};

class TupleList : Tuple {
public:
   Tuple *Top,
         *Bottom;

   void  Append( Tuple *t );
   TupleList( );
   ~TupleList( );
};
