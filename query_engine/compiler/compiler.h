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
   virtual ISR* Compile(const DictionaryView& dict) = 0;
   virtual ~Tuple() = default;
   virtual Self::string debugString(size_t indent = 0) = 0;
};

class TupleList : public Tuple {
public:
   Tuple* left = nullptr;
   Tuple* right = nullptr;
   void append(Tuple* t);
   ~TupleList();
};

class Constraint : public TupleList {
public:
   ISR* Compile(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class BaseConstraint : public TupleList {
public:
   ISR* Compile(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class SimpleConstraint : public Tuple {
public:
   UnaryOpType type = NotUnary;
   Tuple* content = nullptr;
   ISR* Compile(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
   ~SimpleConstraint();
};

class Phrase : public TupleList {
public:
   ISR* Compile(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class SearchWord : public Tuple {
public:
   Self::string text;
   ISR* Compile(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class NestedConstraint : public Tuple {
public:
   Constraint* content = nullptr;
   ISR* Compile(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
   ~NestedConstraint();
};