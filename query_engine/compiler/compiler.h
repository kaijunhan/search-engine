#include "ISR.h"
#include "StringLib.h"

enum UnaryOpType {
   PlusType,
   MinusType,
   NotType,
   NotUnary
};

class Tuple {
public:
   Tuple* next = nullptr;
   virtual ISR* Compile() = 0;
   virtual ~Tuple() = default;
};

class TupleList : public Tuple {
public:
   Tuple* left = nullptr;
   Tuple* right = nullptr;
   void append(Tuple* t);
};

class Constraint : public TupleList {
public:
   ISR* Compile();
};

class BaseConstraint : public TupleList {
public:
   ISR* Compile();
};

class SimpleConstraint : public Tuple {
public:
   UnaryOpType type = NotUnary;
   Tuple* content = nullptr;
   ISR* Compile();
};

class Phrase : public TupleList {
public:
   ISR* Compile();
};

class SearchWord : public Tuple {
public:
   Self::string text;
   ISR* Compile();
};

class NestedConstraint : public Tuple {
public:
   Constraint* content = nullptr;
   ISR* Compile();
};