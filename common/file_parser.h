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

enum class WordsParserDecision {
    Unknown,
    Restricted,
    StopWord,
    English,
};

class WordsParser {
  public:
    Self::HashSet<uint64_t> restricted_words;
    Self::HashSet<uint64_t> stopwords;
    Self::HashSet<uint64_t> english_words;

    WordsParserDecision getDecision(uint64_t hash) const {
        if (english_words.contains(hash)) {
            return WordsParserDecision::English;
        }
        if (restricted_words.contains(hash)) {
            return WordsParserDecision::Restricted;
        }
        if (stopwords.contains(hash)) {
            return WordsParserDecision::StopWord;
        }
        return WordsParserDecision::Unknown;
    }

    WordsParserDecision getDecision(const Self::string &w) const { return getDecision(strHash(w)); }

    WordsParserDecision getDecision(const Self::string_view &w) const {
        return getDecision(strHash(w));
    }

    WordsParser(Self::string &&english_words_path, Self::string &&restricted_words_path,
                Self::string &&stopwords_path)
        : restricted_words([](const uint64_t a, const uint64_t b) { return a == b; },
                           [](const uint64_t key) { return key; }, 300 * 1.5),
          stopwords([](const uint64_t a, const uint64_t b) { return a == b; },
                    [](const uint64_t key) { return key; }, 300 * 1.5),
          english_words([](const uint64_t a, const uint64_t b) { return a == b; },
                        [](const uint64_t key) { return key; }, 13500 * 1.5) {

        FILE *restricted_words_file = fopen(restricted_words_path.cstr(), "r");
        if (!restricted_words_file) {
            throw std::runtime_error(
                ("Unable to open restricted words file: " + restricted_words_path).cstr());
        }

        FILE *stop_words_file = fopen(stopwords_path.cstr(), "r");
        if (!stop_words_file) {
            throw std::runtime_error(("Unable to open stop words file: " + stopwords_path).cstr());
        }

        FILE *english_words_file = fopen(english_words_path.cstr(), "r");
        if (!english_words_file) {
            throw std::runtime_error(
                ("Unable to open english word file: " + english_words_path).cstr());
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

        while (fgets(buf, sizeof(buf), english_words_file) != nullptr) {

            Self::string line(buf);

            if (line[line.size() - 1] == '\n') {
                line.popBack(); // Remove newline character if present
            }

            english_words.insert(strHash(line));

            // Zero out buffer to get rid of residual values
            memset(buf, 0, sizeof(buf));
        }


        restricted_words.Optimize();
        stopwords.Optimize();
        english_words.Optimize();

        fclose(restricted_words_file);
        fclose(stop_words_file);
        fclose(english_words_file);
    }
};
