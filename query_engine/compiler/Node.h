#include "ISR.h"
#include "StringLib.h"

enum UnaryOpType {
   PlusType,
   MinusType,
   NotType,
   NotUnary
};

class Node {
public:
   Node* next = nullptr;
   virtual ISR* genISR(const DictionaryView& dict) = 0;
   virtual ~Node() = default;
   virtual Self::string debugString(size_t indent = 0) = 0;
};

class NodeList : public Node {
public:
   Node* left = nullptr;
   Node* right = nullptr;
   void append(Node* t);
   ~NodeList();
};

class Constraint : public NodeList {
public:
   ISR* genISR(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class BaseConstraint : public NodeList {
public:
   ISR* genISR(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class SimpleConstraint : public Node {
public:
   UnaryOpType type = NotUnary;
   Node* content = nullptr;
   ISR* genISR(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
   ~SimpleConstraint();
};

class Phrase : public NodeList {
public:
   ISR* genISR(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class SearchWord : public Node {
public:
   Self::string text;
   ISR* genISR(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
};

class NestedConstraint : public Node {
public:
   Constraint* content = nullptr;
   ISR* genISR(const DictionaryView& dict);
   Self::string debugString(size_t indent = 0);
   ~NestedConstraint();
};