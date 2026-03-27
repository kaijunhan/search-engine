#include "QueryCompiler.h"

bool QueryCompiler::FindOrOp() {
    if (!stream.Match(TokenOR)) {
        return false;
    }
    return true;
}

bool QueryCompiler::FindAndOp() {
    if (!stream.Match(TokenAND)) {
        return false;
    }
    return true;
}

Constraint *QueryCompiler::FindConstraint() {
    BaseConstraint *t = FindBaseConstraint();
    if (!t) {
        return nullptr;
    }
    Constraint *node = new Constraint;
    node->append(t);
    while (FindOrOp()) {
        BaseConstraint *t2 = FindBaseConstraint();
        if (!t2) {
            delete node;
            return nullptr;
        }
        node->append(t2);
    }
    return node;
}

bool QueryCompiler::FindUnaryOp(UnaryOpType &type) {
    if (stream.Match(TokenPlus)) {
        type = PlusType;
        return true;
    }
    if (stream.Match(TokenMinus)) {
        type = MinusType;
        return true;
    }
    if (stream.Match(TokenNOT)) {
        type = NotType;
        return true;
    }
    return false;
}

SimpleConstraint *QueryCompiler::FindSimpleConstraint() {
    SimpleConstraint *node = new SimpleConstraint;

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

    UnaryOpType op_type;
    if (FindUnaryOp(op_type)) {
        node->type = op_type;
        SimpleConstraint *t3 = FindSimpleConstraint();
        if (!t3) {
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

BaseConstraint *QueryCompiler::FindBaseConstraint() {
    SimpleConstraint *t = FindSimpleConstraint();
    if (!t) {
        return nullptr;
    }
    BaseConstraint *node = new BaseConstraint;
    node->append(t);
    while (true) {
        bool hasAnd = FindAndOp();
        SimpleConstraint *t2 = FindSimpleConstraint();
        if (!t2) {
            if (hasAnd) {
                delete node;
                return nullptr;
            }
            break;
        }
        node->append(t2);
    }
    return node;
}

Phrase *QueryCompiler::FindPhrase() {
    if (!stream.Match(TokenDoubleQuote)) {
        return nullptr;
    }

    Phrase *phrase = new Phrase;
    while (SearchWord *word = FindSearchWord()) {
        phrase->append(word);
    }

    if (!stream.Match(TokenDoubleQuote)) {
        delete phrase;
        return nullptr;
    }

    return phrase;
}

NestedConstraint *QueryCompiler::FindNestedConstraint() {
    if (!stream.Match(TokenLeftParenthesis)) {
        return nullptr;
    }

    Constraint *child = FindConstraint();
    if (!child) {
        return nullptr;
    }

    NestedConstraint *node = new NestedConstraint;
    node->content = child;

    if (!stream.Match(TokenRightParenthesis)) {
        delete node;
        return nullptr;
    }

    return node;
}

SearchWord *QueryCompiler::FindSearchWord() {
    SearchWord *word = new SearchWord;
    if (!stream.TryToTakeWord(word->text)) {
        delete word;
        return nullptr;
    }
    return word;
}

QueryCompiler::QueryCompiler(const Self::string &query) : stream(query) {}

std::optional<Self::UniquePtr<Constraint>> QueryCompiler::compileAST(const Self::string &query) {
    QueryCompiler compiler(query);
    Constraint *root = compiler.FindConstraint();
    if (!root) {
        return std::nullopt;
    }
    return Self::UniquePtr<Constraint>(root);
}

Self::string QueryCompiler::stringAST(const Self::string &query) {
    std::optional<Self::UniquePtr<Constraint>> root = compileAST(query);
    if (!root) {
        return "Error: Failed to parse.";
    }
    return root.value()->debugString();
}

std::optional<Self::UniquePtr<ISR>> QueryCompiler::compileISR(const Self::string &query,
                                                              const DictionaryView &dict) {
    std::optional<Self::UniquePtr<Constraint>> root = compileAST(query);
    if (!root) {
        return std::nullopt;
    }
    return root.value()->genISR(dict);
}