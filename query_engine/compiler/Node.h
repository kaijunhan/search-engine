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
    virtual std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const = 0;
    virtual ~Node() = default;
    virtual Self::string debugString(size_t indent = 0) const = 0;
};

class NodeList : public Node {
  public:
    Node *left = nullptr;
    Node *right = nullptr;
    void append(Node *t);
    ~NodeList() override;
};

class Constraint : public NodeList {
  public:
    std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const override;
    Self::string debugString(size_t indent = 0) const override;
};

class BaseConstraint : public NodeList {
  public:
    std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const override;
    Self::string debugString(size_t indent = 0) const override;
};

class SimpleConstraint : public Node {
  public:
    std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const override;
    Self::string debugString(size_t indent = 0) const override;
    bool isNegated() const;
    ~SimpleConstraint();
    UnaryOpType type = NotUnary;
    Node *content = nullptr;
};

class Phrase : public NodeList {
  public:
    std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const override;
    Self::string debugString(size_t indent = 0) const override;
};

class SearchWord : public Node {
  public:
    Self::string text;
    std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const override;
    Self::string debugString(size_t indent = 0) const override;
};

class NestedConstraint : public Node {
  public:
    Constraint *content = nullptr;
    std::optional<UniquePtr<ISR> > genISR(const DictionaryView &dict) const override;
    Self::string debugString(size_t indent = 0) const override;
    ~NestedConstraint();
};