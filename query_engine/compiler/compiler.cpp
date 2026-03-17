#include "compiler.h"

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

ISR* Constraint::Compile(){
    ISR* res = left->Compile();
    for (Tuple* node = left->next; node != nullptr; node = node->next){
        res = new OrISR(res, node->Compile());
    }
    return res;
}

Self::string Constraint::debugString(){
    Self::string s = "OR ( ";
    for (Tuple* node = left; node!=nullptr; node = node->next){
        s += " ";
        s += node->debugString();
    }
    s += ")";
    return s;
}

ISR* BaseConstraint::Compile(){
    ISR* res = left->Compile();
    for (Tuple* node = left->next; node != nullptr; node = node->next){
        res = new AndISR(res, node->Compile());
    }
    return res;
}

Self::string BaseConstraint::debugString(){
    Self::string s = "AND ( ";
    for (Tuple* node = left; node!=nullptr; node = node->next){
        s += " ";
        s += node->debugString();
    }
    s += ")";
    return s;
}

ISR* SimpleConstraint::Compile(){
    // TODO: update with unary operations
    return content->Compile();
}

Self::string SimpleConstraint::debugString(){
    Self::string s;
    switch (type) {
        case MinusType:
            s = "-( ";
            break;
        case PlusType:
            s = "+( ";
            break;
        case NotType:
            s = "!( ";
            break;
        default:
            return content->debugString();
    }
    s += content->debugString();
    s += " )";
    return s;
}

ISR* Phrase::Compile(){
    ISR* res = left->Compile();
    for (Tuple* node = left->next; node != nullptr; node = node->next){
        res = new PhraseISR(res, node->Compile());
    }
    return res;
}

Self::string Phrase::debugString(){
    Self::string s = "Phrase ( ";
    for (Tuple* node = left; node!=nullptr; node = node->next){
        s += " ";
        s += node->debugString();
    }
    s += ")";
    return s;
}

ISR* SearchWord::Compile(){
    return new WordISR(text);
}

Self::string SearchWord::debugString(){
    return text;
}

ISR* NestedConstraint::Compile(){
    return content->Compile();
}

Self::string NestedConstraint::debugString(){
    Self::string s = "( ";
    s += content->debugString();
    s += " )";
    return s;
}