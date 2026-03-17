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
   virtual Self::string debugString() = 0;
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
   Self::string debugString();
};

class BaseConstraint : public TupleList {
public:
   ISR* Compile();
   Self::string debugString();
};

class SimpleConstraint : public Tuple {
public:
   UnaryOpType type = NotUnary;
   Tuple* content = nullptr;
   ISR* Compile();
   Self::string debugString();
};

class Phrase : public TupleList {
public:
   ISR* Compile();
   Self::string debugString();
};

class SearchWord : public Tuple {
public:
   Self::string text;
   ISR* Compile();
   Self::string debugString();
};

class NestedConstraint : public Tuple {
public:
   Constraint* content = nullptr;
   ISR* Compile();
   Self::string debugString();
};