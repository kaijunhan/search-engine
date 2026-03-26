#include "Node.h"
#include "VectorLib.h"
#include "composite_ISR.h"

void NodeList::append(Node *t) {
    if (!t) {
        return;
    }

    t->next = nullptr;

    if (!left) {
        left = t;
        right = t;
        return;
    }

    right->next = t;
    right = t;
}

Self::string indentation(size_t indent) {
    Self::string s = "";
    for (size_t i = 0; i < indent; i++) {
        s.pushBack(' ');
        s.pushBack(' ');
        s.pushBack(' ');
    }
    return s;
}

UniquePtr<ISR> Constraint::genISR(const DictionaryView &dict) const {
    Self::vector<UniquePtr<ISR>> v;
    for (Node *node = left; node != nullptr; node = node->next) {
        v.pushBack(node->genISR(dict));
    }
    return UniquePtr<OrISR>::make(std::move(v));
}

Self::string Constraint::debugString(size_t indent) const {
    if (left == right) {
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "OR\n";
    for (Node *node = left; node != nullptr; node = node->next) {
        s += node->debugString(indent + 1);
    }
    return s;
}

UniquePtr<ISR> BaseConstraint::genISR(const DictionaryView &dict) const {
    Self::vector<UniquePtr<ISR>> v;
    for (Node *node = left; node != nullptr; node = node->next) {
        v.pushBack(node->genISR(dict));
    }
    return UniquePtr<AndISR>::make(std::move(v), dict.openEndDocISR());
}

Self::string BaseConstraint::debugString(size_t indent) const {
    if (left == right) {
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "AND\n";
    for (Node *node = left; node != nullptr; node = node->next) {
        s += node->debugString(indent + 1);
    }
    return s;
}

UniquePtr<ISR> SimpleConstraint::genISR(const DictionaryView &dict) const {
    // TODO: Check if this matches what -, +, and NOT should do
    if (type == MinusType || type == NotType) {
        return UniquePtr<ContainerISR>::make(UniquePtr<ISR>(), content->genISR(dict));
    } else if (type == PlusType) {
        return UniquePtr<ContainerISR>::make(content->genISR(dict), UniquePtr<ISR>());
    }
    return content->genISR(dict);
}

Self::string SimpleConstraint::debugString(size_t indent) const {
    Self::string s = indentation(indent);
    switch (type) {
    case MinusType:
        s += "MINUS\n";
        break;
    case PlusType:
        s += "PLUS\n";
        break;
    case NotType:
        s += "NOT\n";
        break;
    default:
        return content->debugString(indent);
    }
    s += content->debugString(indent + 1);
    return s;
}

UniquePtr<ISR> Phrase::genISR(const DictionaryView &dict) const {
    Self::vector<UniquePtr<ISR>> v;
    for (Node *node = left; node != nullptr; node = node->next) {
        v.pushBack(node->genISR(dict));
    }
    return UniquePtr<PhraseISR>::make(std::move(v));
}

Self::string Phrase::debugString(size_t indent) const {
    if (left == right) {
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "Phrase\n";
    for (Node *node = left; node != nullptr; node = node->next) {
        s += node->debugString(indent + 1);
    }
    return s;
}

UniquePtr<ISR> SearchWord::genISR(const DictionaryView &dict) const {
    auto isr = dict.openISR(text.cstr());
    if (!isr) {
        return UniquePtr<ISR>();
    }
    return UniquePtr<WordISR>::make(std::move(*isr));
}

Self::string SearchWord::debugString(size_t indent) const {
    Self::string s = indentation(indent);
    s += text;
    s += "\n";
    return s;
}

UniquePtr<ISR> NestedConstraint::genISR(const DictionaryView &dict) const {
    return content->genISR(dict);
}

Self::string NestedConstraint::debugString(size_t indent) const {
    Self::string s = indentation(indent);
    s += "Nested\n";
    s += content->debugString(indent + 1);
    return s;
}

NodeList::~NodeList() {
    Node *node = left;
    while (node != nullptr) {
        Node *next = node->next;
        delete node;
        node = next;
    }
}

SimpleConstraint::~SimpleConstraint() { delete content; }

NestedConstraint::~NestedConstraint() { delete content; }