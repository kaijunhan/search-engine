#include "compiler.h"
#include "VectorLib.h"

void TupleList::append(Tuple* t){
    if (!t){
        return;
    }

    t->next = nullptr;

    if (!left){
        left = t;
        right = t;
        return;
    }

    right->next = t;
    right = t;
}

Self::string indentation(size_t indent){
    Self::string s = "";
    for (size_t i = 0; i<indent; i++){
        s.pushBack(' ');
        s.pushBack(' ');
        s.pushBack(' ');
    }
    return s;
}

ISR* Constraint::Compile(){
    Self::vector<ISR*> v;
    for (Tuple* node = left; node != nullptr; node = node->next){
        v.pushBack(node->Compile());
    }
    return new OrISR(v);
}

Self::string Constraint::debugString(size_t indent){
    if (left == right){
        return left->debugString(indent);
    }
    
    Self::string s = indentation(indent);
    s += "OR\n";
    for (Tuple* node = left; node!=nullptr; node = node->next){
        s += node->debugString(indent + 1);
    }
    return s;
}

ISR* BaseConstraint::Compile(){
    Self::vector<ISR*> v;
    for (Tuple* node = left; node != nullptr; node = node->next){
        v.pushBack(node->Compile());
    }
    return new AndISR(v);
}

Self::string BaseConstraint::debugString(size_t indent){
    if (left == right){
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "AND\n";
    for (Tuple* node = left; node!=nullptr; node = node->next){
        s += node->debugString(indent + 1);
    }
    return s;
}

ISR* SimpleConstraint::Compile(){
    // TODO: Check if this matches what -, +, and NOT should do
    if (type == MinusType || type == NotType){
        return new ContainerISR(nullptr, content->Compile());
    } else if (type == PlusType){
        return new ContainerISR(content->Compile(), nullptr);
    }
    return content->Compile();
}

Self::string SimpleConstraint::debugString(size_t indent){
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
    s += content->debugString(indent+1);
    return s;
}

ISR* Phrase::Compile(){
    Self::vector<ISR*> v;
    for (Tuple* node = left; node != nullptr; node = node->next){
        v.pushBack(node->Compile());
    }
    return new PhraseISR(v);
}

Self::string Phrase::debugString(size_t indent){
    if (left == right){
        return left->debugString(indent);
    }

    Self::string s = indentation(indent);
    s += "Phrase\n";
    for (Tuple* node = left; node!=nullptr; node = node->next){
        s += node->debugString(indent+1);
    }
    return s;
}

ISR* SearchWord::Compile(){
    // TODO
    return nullptr;
}

Self::string SearchWord::debugString(size_t indent){
    Self::string s = indentation(indent);
    s += text;
    s += "\n";
    return s;
}

ISR* NestedConstraint::Compile(){
    return content->Compile();
}

Self::string NestedConstraint::debugString(size_t indent){
    Self::string s = indentation(indent);
    s += "Nested\n";
    s += content->debugString(indent+1);
    return s;
}

TupleList::~TupleList(){
    Tuple* node = left;
    while (node != nullptr){
        Tuple* next = node->next;
        delete node;
        node = next;
    }
}

SimpleConstraint::~SimpleConstraint(){
    delete content;
}

NestedConstraint::~NestedConstraint(){
    delete content;
}