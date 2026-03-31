#pragma once

#include "StringLib.h"

enum QueryTokenType {
    TokenWord,
    TokenPlus,
    TokenNOT,
    TokenOR,
    TokenAND,
    TokenMinus,
    TokenDoubleQuote,
    TokenLeftParenthesis,
    TokenRightParenthesis
};

class Token {
  public:
    virtual QueryTokenType GetTokenType() const = 0;
    virtual Self::string TokenString() const { return ""; }
    virtual ~Token() = default;
};

class Word : public Token {
  public:
    QueryTokenType GetTokenType() const { return TokenWord; }
    Self::string TokenString() const { return s; }
    Word(const Self::string &s) : s(s) {}

  private:
    const Self::string s;
};

class SpecialToken : public Token {
  public:
    QueryTokenType GetTokenType() const { return token_type; }
    SpecialToken(QueryTokenType t) : token_type(t) {}

  private:
    QueryTokenType token_type;
};

class TokenStream {
  public:
    /**
     * Attempt to match and consume a token of type word
     * Returns the true and sets s to the word if the word token was matched and consumed, false
     * otherwise Deletes old token object
     */
    bool TryToTakeWord(Self::string &s);

    /*
    Attempts to match and consume a token of any type that is not a word type
    Returns true and sets s to the token found if it was matched and consumed, false otherwise
    Deletes old token object
    */
    bool TryToTakeNonWord(Self::string &s);

    /*
    Returns true if there are no more tokens left in the stream.
    Returns false otherwise
    */
    bool empty();

    /**
     * Attempt to match and consume a specific token type
     * Returns true if the token type was matched and consumed, false otherwise
     * Deletes old token object
     */
    bool Match(QueryTokenType t);

    TokenStream() = default;
    TokenStream(const Self::string &query);

  private:
    // The input we receive
    Self::string input;

    // Where we currently are in the input
    size_t position{0};
    Token *current_token = nullptr;

    /**
     * Returns current token
     */
    Token *CurrentToken();

    /**
     * Consumes and returns current token
     */
    Token *TakeToken();

    /**
     * Updates current token and moves position
     */
    void UpdateCurrentToken();
};