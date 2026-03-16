#include "ISR.h"

class Tuple {
public:
   Tuple* next = nullptr;
   virtual ISR* Compile();
   virtual ~Tuple() = default;
};

class TupleList : public Tuple {
public:
   Tuple* top = nullptr;
   Tuple* bottom = nullptr;
   void append(Tuple* t);
};

class Constraint : public TupleList {

};

class BaseConstraint : public TupleList {

};

class SimpleConstraint : public Tuple {
public:
   Tuple* unary_op = nullptr;
   Tuple* content = nullptr;
};

class UnaryOp : public Tuple {
public:
   char type;
};

class Phrase : public TupleList {

};

class SearchWord : public Tuple {
public:
   Self::string text;
};

class NestedConstraint : public Tuple {
public:
   Constraint* content = nullptr;
};