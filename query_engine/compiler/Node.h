#pragma once

#include "StringLib.h"
#include "base_types.h"
#include "index_views.h"
#include "smart_ptr.h"

using Self::UniquePtr;

enum UnaryOpType { PlusType, MinusType, NotType, NotUnary };

class Node {
  public:
    Node *next = nullptr;
    virtual UniquePtr<ISR> genISR(const DictionaryView &dict) = 0;
    virtual ~Node() = default;
    virtual Self::string debugString(size_t indent = 0) = 0;
};

class NodeList : public Node {
  public:
    Node *left = nullptr;
    Node *right = nullptr;
    void append(Node *t);
    ~NodeList();
};

class Constraint : public NodeList {
  public:
    UniquePtr<ISR> genISR(const DictionaryView &dict) override;
    Self::string debugString(size_t indent = 0) override;
};

class BaseConstraint : public NodeList {
  public:
    UniquePtr<ISR> genISR(const DictionaryView &dict) override;
    Self::string debugString(size_t indent = 0) override;
};

class SimpleConstraint : public Node {
  public:
    UnaryOpType type = NotUnary;
    Node *content = nullptr;
    UniquePtr<ISR> genISR(const DictionaryView &dict) override;
    Self::string debugString(size_t indent = 0) override;
    ~SimpleConstraint();
};

class Phrase : public NodeList {
  public:
    UniquePtr<ISR> genISR(const DictionaryView &dict) override;
    Self::string debugString(size_t indent = 0) override;
};

class SearchWord : public Node {
  public:
    Self::string text;
    UniquePtr<ISR> genISR(const DictionaryView &dict) override;
    Self::string debugString(size_t indent = 0) override;
};

class NestedConstraint : public Node {
  public:
    Constraint *content = nullptr;
    UniquePtr<ISR> genISR(const DictionaryView &dict) override;
    Self::string debugString(size_t indent = 0) override;
    ~NestedConstraint();
};