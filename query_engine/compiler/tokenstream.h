#include <fstream>
#include "StringLib.h"

enum QueryTokenType {
   TokenInvalid = -1, 
   TokenEOF = 0,
   TokenNotBuiltin,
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
   virtual QueryTokenType GetTokenType( ) const;
   virtual char *TokenString( ) const {
      return nullptr;
   }
};

class NotBuiltin : Token {
   public:
      QueryTokenType GetTokenType( ) const {
         return TokenNotBuiltin;
      }
      char *TokenString( ) const {
         return string;
      }
   private:
      char *string;
};


class TokenStream
{
public:
   Token *CurrentToken();
   Token *TakeToken();
   bool Match(QueryTokenType t);
   TokenStream();
   TokenStream(Self::string& query);

private:
   // The input we receive, with only relevant characters left
   std::string input;
   // Where we currently are in the input
   size_t location { 0 };
};