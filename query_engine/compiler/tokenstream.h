#include <fstream>
#include "StringLib.h"

enum TokenType {
   TokenInvalid = -1, 
   TokenEOF = 0,
   TokenNotBuiltin,
   TokenPlus, 
   TokenNOT, 
   TokenMinus,
   TokenDoubleQuote
};


class Token {
public:
   virtual TokenType GetTokenType( ) const;
   virtual char *TokenString( ) const {
      return nullptr;
   }
};

class NotBuiltin : Token {
   public:
      TokenType GetTokenType( ) const {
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
   bool Match(TokenType t);
   TokenStream();
   TokenStream(char *filename);
   TokenStream(std::ifstream &is);

private:
   std::ifstream input;
   Self::string currentTokenString;
   Token *currentToken;
};