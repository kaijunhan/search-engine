#include "parser.h"

bool QueryParser::FindOrOp() {
    Token* tok = stream.CurrentToken();
    if (!tok || tok->GetTokenType() != TokenOR) {
        return false;
    }

    stream.TakeToken();
    return true;
}

bool QueryParser::FindAndOp() {
    Token* tok = stream.CurrentToken();
    if (!tok || tok->GetTokenType() != TokenAND) {
        return false;
    }

    stream.TakeToken();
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
    Token* tok = stream.CurrentToken();
    if (!tok) {
        return nullptr;
    }

    UnaryOp* node = new UnaryOp;

    if (tok->GetTokenType() == TokenPlus){
        stream.TakeToken();
        node->type = '+';
        return node;
    }
    if (tok->GetTokenType() == TokenMinus){
        stream.TakeToken();
        node->type = '-';
        return node;
    }
    if (tok->GetTokenType() == TokenNOT){
        stream.TakeToken();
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
    Token* tok = stream.CurrentToken();
    if (!tok || tok->GetTokenType() != TokenDoubleQuote ) {
        return nullptr;
    }
    stream.TakeToken();

    Phrase* phrase = new Phrase;
    while (SearchWord* word = FindSearchWord()){
        phrase->append(word);
    }

    Token* tok2 = stream.CurrentToken();
    if (!tok2 || tok2->GetTokenType() != TokenDoubleQuote ) {
        delete phrase;
        return nullptr;
    }
    stream.TakeToken();

    return phrase;
}

NestedConstraint* QueryParser::FindNestedConstraint() {
    Token* tok = stream.CurrentToken();
    if (!tok || tok->GetTokenType() != TokenLeftParenthesis ) {
        return nullptr;
    }
    stream.TakeToken();

    Constraint* child = FindConstraint();
    if (!child){
        return nullptr;
    }

    NestedConstraint* node = new NestedConstraint;
    node->content = child;

    Token* tok2 = stream.CurrentToken();
    if (!tok2 || tok2->GetTokenType() != TokenRightParenthesis ) {
        delete node;
        return nullptr;
    }
    stream.TakeToken();
    return node;
}

SearchWord* QueryParser::FindSearchWord() {
    Token* tok = stream.CurrentToken();
    if (!tok || tok->GetTokenType() != TokenNotBuiltin) {
        return nullptr;
    }
    stream.TakeToken();

    SearchWord* word = new SearchWord;
    word->text = tok->TokenString();
    return word;
}

QueryParser::QueryParser(Self::string& query) : stream(query) {}