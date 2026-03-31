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

std::optional<UniquePtr<ISR>> Constraint::genISR(const DictionaryView &dict) const {
    if (left == right && left) {
        return left->genISR(dict);
    }

    Self::vector<UniquePtr<ISR>> v;
    for (Node *node = left; node != nullptr; node = node->next) {
        if (auto isr = node->genISR(dict)) {
            v.pushBack(std::move(isr.value()));
        }
    }
    if (v.empty()) {
        return std::nullopt;
    }
    return UniquePtr<OrISR>::make(std::move(v));
}

Self::string Constraint::debugString(size_t indent) const {
    if (left == right && left) {
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "OR\n";
    for (Node *node = left; node != nullptr; node = node->next) {
        s += node->debugString(indent + 1);
    }
    return s;
}

std::optional<UniquePtr<ISR>> BaseConstraint::genISR(const DictionaryView &dict) const {
    if (left == right && left && !static_cast<SimpleConstraint *>(left)->isNegated()) {
        return left->genISR(dict);
    }

    Self::vector<UniquePtr<ISR>> contained;
    Self::vector<UniquePtr<ISR>> excluded;
    for (Node *node = left; node != nullptr; node = node->next) {
        SimpleConstraint *sc_node = static_cast<SimpleConstraint *>(node);
        auto isr = sc_node->genISR(dict);
        if (sc_node->isNegated()) {
            if (!isr) {
                continue;
            }
            excluded.pushBack(std::move(isr.value()));
        } else {
            if (!isr) {
                return std::nullopt;
            }
            contained.pushBack(std::move(isr.value()));
        }
    }
    if (contained.empty()) {
        return std::nullopt;
    }
    if (excluded.empty() && contained.size() == 1) {
        return std::move(contained[0]);
    }
    return UniquePtr<ContainerISR>::make(std::move(contained), dict.openDocEndISR(),
                                         std::move(excluded));
}

Self::string BaseConstraint::debugString(size_t indent) const {
    if (left == right && left) {
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "AND\n";
    for (Node *node = left; node != nullptr; node = node->next) {
        s += node->debugString(indent + 1);
    }
    return s;
}

std::optional<UniquePtr<ISR>> SimpleConstraint::genISR(const DictionaryView &dict) const {
    return content->genISR(dict);
}

bool SimpleConstraint::isNegated() const { return type == NotType || type == MinusType; }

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

std::optional<UniquePtr<ISR>> Phrase::genISR(const DictionaryView &dict) const {
    if (left == right && left) {
        return left->genISR(dict);
    }

    Self::vector<UniquePtr<ISR>> v;
    for (Node *node = left; node != nullptr; node = node->next) {
        if (auto isr = node->genISR(dict)) {
            v.pushBack(std::move(isr.value()));
        } else {
            return std::nullopt;
        }
    }
    if (v.empty()) {
        return std::nullopt;
    }
    return UniquePtr<PhraseISR>::make(std::move(v));
}

Self::string Phrase::debugString(size_t indent) const {
    if (left == right && left) {
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "Phrase\n";
    for (Node *node = left; node != nullptr; node = node->next) {
        s += node->debugString(indent + 1);
    }
    return s;
}

std::optional<UniquePtr<ISR>> SearchWord::genISR(const DictionaryView &dict) const {
    auto isr = dict.openISR(text.cstr());
    if (!isr) {
        std::cerr << "Failed to open ISR for " << text << std::endl;
        return std::nullopt;
    }
    return UniquePtr<WordISR>::make(std::move(*isr));
}

Self::string SearchWord::debugString(size_t indent) const {
    Self::string s = indentation(indent);
    s += text;
    s += "\n";
    return s;
}

std::optional<UniquePtr<ISR>> NestedConstraint::genISR(const DictionaryView &dict) const {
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