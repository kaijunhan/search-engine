#include <sstream>
#include <algorithm>
#include <random>
#include <regex>

class Stemmer {
public:
    /*
        EFFECTS:
        - applies basic stemming rules by removing common suffixes ("ing", "ed", "es", "s", "er").
        - ensure stemmed word is not too short 
    */
    std::string stem(const std::string& text) {
        if (text.size() <= 3) {
            return text;
        }

        std::string stemmed = text;

        if (std::regex_match(text, std::regex(".*ing$"))) {
            if (text.size() > 4 && text[text.size() - 4] == text[text.size() - 5]) {
                stemmed = text.substr(0, text.size() - 4);
            }
            else {
                stemmed = text.substr(0, text.size() - 3);
            }
        }
        else if (std::regex_match(text, std::regex(".*ed$"))) {
            stemmed = text.substr(0, text.size() - 2);
        }
        else if (std::regex_match(text, std::regex(".*es$"))) {
            stemmed = text.substr(0, text.size() - 2);
        }
        else if (std::regex_match(text, std::regex(".*s$"))) {
            stemmed = text.substr(0, text.size() - 1);
        }
        else if (std::regex_match(text, std::regex(".*er$"))) {
            stemmed = text.substr(0, text.size() - 2);
        }

        if (stemmed.size() < 3) {
            return text;
        }
        return stemmed;
    }

}



