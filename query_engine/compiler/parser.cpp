#include "parser.h"

bool QueryParser::FindOrOp() {
    if (!stream.Match(TokenOR)) {
        return false;
    }
    return true;
}

bool QueryParser::FindAndOp() {
    if (!stream.Match(TokenAND)) {
        return false;
    }
    return true;
}

Constraint* QueryParser::FindConstraint() {
    BaseConstraint *t = FindBaseConstraint();
    if (!t) {
        return nullptr;
    }
    Constraint* node = new Constraint;
    node->append(t);
    while (FindOrOp()) {
        BaseConstraint *t2 = FindBaseConstraint();
        if (!t2){
            delete node;
            return nullptr;
        }
        node->append(t2);
    }
    return node;
}

UnaryOp* QueryParser::FindUnaryOp(){
    UnaryOp* node = new UnaryOp;

    if (stream.Match(TokenPlus)){
        node->type = '+';
        return node;
    }
    if (stream.Match(TokenMinus)){
        node->type = '-';
        return node;
    }
    if (stream.Match(TokenNOT)){
        node->type = 'N';
        return node;
    }

    delete node;
    return nullptr;
}

SimpleConstraint* QueryParser::FindSimpleConstraint() {
    SimpleConstraint* node = new SimpleConstraint;

    Phrase *t = FindPhrase();
    if (t) {
        node->content = t;
        return node;
    }

    NestedConstraint *t2 = FindNestedConstraint();
    if (t2) {
        node->content = t2;
        return node;
    }

    UnaryOp* op = FindUnaryOp();
    if (op) {
        node->unary_op = op;
        SimpleConstraint *t3 = FindSimpleConstraint();
        if (!t3){
            delete op;
            delete node;
            return nullptr;
        }
        node->content = t3;
        return node;
    }

    SearchWord *t4 = FindSearchWord();
    if (t4) {
        node->content = t4;
        return node;
    }

    delete node;
    return nullptr;
}

BaseConstraint* QueryParser::FindBaseConstraint() {
    SimpleConstraint *t = FindSimpleConstraint();
    if (!t) {
        return nullptr;
    }
    BaseConstraint* node = new BaseConstraint;
    node->append(t);
    while (true) {
        bool hasAnd = FindAndOp();
        SimpleConstraint *t2 = FindSimpleConstraint();
        if (!t2){
            if (hasAnd){
                delete node;
                return nullptr;
            }
            break;
        }
        node->append(t2);
    }
    return node;
}

Phrase* QueryParser::FindPhrase() {
    if (!stream.Match(TokenDoubleQuote)){
        return nullptr;
    }

    Phrase* phrase = new Phrase;
    while (SearchWord* word = FindSearchWord()){
        phrase->append(word);
    }

    if (!stream.Match(TokenDoubleQuote)){
        delete phrase;
        return nullptr;
    }

    return phrase;
}

NestedConstraint* QueryParser::FindNestedConstraint() {
    if (!stream.Match(TokenLeftParenthesis)){
        return nullptr;
    }

    Constraint* child = FindConstraint();
    if (!child){
        return nullptr;
    }

    NestedConstraint* node = new NestedConstraint;
    node->content = child;

    if (!stream.Match(TokenRightParenthesis)){
        delete node;
        return nullptr;
    }

    return node;
}

SearchWord* QueryParser::FindSearchWord() {
    SearchWord* word = new SearchWord;
    if (!stream.TryToTakeWord(word->text)){
        delete word;
        return nullptr;
    }
    return word;
}

QueryParser::QueryParser(const Self::string& query) : stream(query) {}