#include "tokenstream.h"
#include "Node.h"
#include <algorithm>
#include <assert.h>

Token *TokenStream::CurrentToken() { return current_token; }

bool isWhitespace(char c) {
    const char *special_chars = " \r\t\n";
    for (char other_c : Self::string(special_chars)) {
        if (other_c == c) {
            return true;
        }
    }
    return false;
}

bool isWordChar(char c) {
    const char *special_chars = "()|&\"+-";
    for (char other_c : Self::string(special_chars)) {
        if (other_c == c) {
            return false;
        }
    }
    return !isWhitespace(c);
}

void TokenStream::UpdateCurrentToken() {
    while (position < input.size() && isWhitespace(input[position])) {
        ++position;
    }

    if (position >= input.size()) {
        current_token = nullptr;
        return;
    }

    // TODO: Get next token and update position
    switch (input[position]) {
    case '\"':
        current_token = new SpecialToken(TokenDoubleQuote);
        ++position;
        break;

    case '(':
        current_token = new SpecialToken(TokenLeftParenthesis);
        ++position;
        break;

    case ')':
        current_token = new SpecialToken(TokenRightParenthesis);
        ++position;
        break;

    case '+':
        current_token = new SpecialToken(TokenPlus);
        ++position;
        break;

    case '-':
        current_token = new SpecialToken(TokenMinus);
        ++position;
        break;

    case '|':
        current_token = new SpecialToken(TokenOR);
        ++position;
        if (position < input.size() && input[position] == '|') {
            ++position;
        }
        break;

    case '&':
        current_token = new SpecialToken(TokenAND);
        ++position;
        if (position < input.size() && input[position] == '&') {
            ++position;
        }
        break;

    default:
        Self::string word = "";
        while (position < input.size() && isWordChar(input[position])) {
            word.pushBack(input[position]);
            ++position;
        }
        // if (word == "not") {
        //     current_token = new SpecialToken(TokenNOT);
        // } else if (word == "and") {
        //     current_token = new SpecialToken(TokenAND);
        // } else if (word == "or") {
        //     current_token = new SpecialToken(TokenOR);
        // } else {
        //     current_token = new Word(word);
        // }
        current_token = new Word(word);
        break;
    }
}

Token *TokenStream::TakeToken() {
    Token *ret = current_token;

    UpdateCurrentToken();

    return ret;
}

bool TokenStream::TryToTakeWord(Self::string &found_word) {
    Token *tok = CurrentToken();
    if (!tok || tok->GetTokenType() != TokenWord) {
        return false;
    }
    TakeToken();

    found_word = tok->TokenString();

    delete tok;
    return true;
}

bool TokenStream::TryToTakeNonWord(Self::string &s) {
    Token *tok = CurrentToken();
    if (!tok || tok->GetTokenType() == TokenWord) {
        return false;
    }
    TakeToken();

    s = tok->TokenString();

    delete tok;
    return true;
}

bool TokenStream::empty() { return !CurrentToken(); }

bool TokenStream::Match(QueryTokenType t) {
    Token *tok = CurrentToken();
    if (!tok || tok->GetTokenType() != t) {
        return false;
    }
    TakeToken();

    delete tok;
    return true;
}

TokenStream::TokenStream(const Self::string &query) : input(query) { UpdateCurrentToken(); }
