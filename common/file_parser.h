#pragma once

#include "StringLib.h"
#include "hashing_structures/Common.h"
#include "hashing_structures/HashTable.h"
#include "hashing_structures/hashset.h"
#include <stdio.h>
#include <stdlib.h>

class WeightParser {
  public:
    Self::HashTable<Self::string, float> weights;

    WeightParser(Self::string &&weight_path)
        : weights([](const Self::string &a, const Self::string &b) { return a == b; },
                  [](const Self::string &key) { return strHash(key); }, 128) {

        FILE *weight_file = fopen(weight_path.cstr(), "r");

        if (!weight_file) {
            throw std::runtime_error(("Unable to open weights files: " + weight_path).cstr());
        }

        char buf[100] = {0};
        char var_name[100] = {0};
        float var_value;

        while (fscanf(weight_file, "%s = %f", var_name, &var_value) != EOF) {
            weights.emplace(var_name, var_value);
            // Zero out buffer to get rid of residual values
            memset(var_name, 0, sizeof(buf));
        }

        fclose(weight_file);
    }
};

enum class BannedWordsParserDecision {
    None,
    Restricted,
    StopWord,
};

class BannedWordsParser {
  public:
    Self::HashSet<uint64_t> restricted_words;
    Self::HashSet<uint64_t> stopwords;

    BannedWordsParserDecision getDecision(uint64_t hash) const {
        if (restricted_words.contains(hash)) {
            return BannedWordsParserDecision::Restricted;
        }
        if (stopwords.contains(hash)) {
            return BannedWordsParserDecision::StopWord;
        }
        return BannedWordsParserDecision::None;
    }

    BannedWordsParserDecision getDecision(const Self::string &w) const {
        return getDecision(strHash(w));
    }

    BannedWordsParserDecision getDecision(const Self::string_view &w) const {
        return getDecision(strHash(w));
    }

    BannedWordsParser(Self::string &&banned_words_path, Self::string &&restricted_words_path,
                      Self::string &&stopwords_path)
        : restricted_words([](const uint64_t a, const uint64_t b) { return a == b; },
                           [](const uint64_t key) { return key; }, 300 * 1.5),
          stopwords([](const uint64_t a, const uint64_t b) { return a == b; },
                    [](const uint64_t key) { return key; }, 300 * 1.5) {

        FILE *restricted_words_file = fopen(restricted_words_path.cstr(), "r");
        if (!restricted_words_file) {
            throw std::runtime_error(
                ("Unable to open restricted words file: " + restricted_words_path).cstr());
        }

        FILE *stop_words_file = fopen(stopwords_path.cstr(), "r");
        if (!stop_words_file) {
            throw std::runtime_error(("Unable to open stop words file: " + stopwords_path).cstr());
        }

        char buf[100] = {0};

        while (fgets(buf, sizeof(buf), restricted_words_file) != nullptr) {

            Self::string line(buf);

            if (line[line.size() - 1] == '\n') {
                line.popBack(); // Remove newline character if present
            }

            restricted_words.insert(strHash(line));

            // Zero out buffer to get rid of residual values
            memset(buf, 0, sizeof(buf));
        }

        while (fgets(buf, sizeof(buf), stop_words_file) != nullptr) {

            Self::string line(buf);

            if (line[line.size() - 1] == '\n') {
                line.popBack(); // Remove newline character if present
            }

            stopwords.insert(strHash(line));

            // Zero out buffer to get rid of residual values
            memset(buf, 0, sizeof(buf));
        }

        fclose(restricted_words_file);
        fclose(stop_words_file);
    }
};
