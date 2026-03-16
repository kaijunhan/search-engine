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

ISR* BaseConstraint::Compile(){
    ISR* res = left->Compile();
    for (Tuple* node = left->next; node != nullptr; node = node->next){
        res = new AndISR(res, node->Compile());
    }
    return res;
}

ISR* SimpleConstraint::Compile(){
    // TODO: update with unary operations
    return content->Compile();
}

ISR* Phrase::Compile(){
    ISR* res = left->Compile();
    for (Tuple* node = left->next; node != nullptr; node = node->next){
        res = new PhraseISR(res, node->Compile());
    }
    return res;
}

ISR* SearchWord::Compile(){
    return new WordISR(text);
}

ISR* NestedConstraint::Compile(){
    return content->Compile();
}

