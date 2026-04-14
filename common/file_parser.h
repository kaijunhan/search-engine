#pragma once

#include "StringLib.h"
#include "hashing_structures/Common.h"
#include "hashing_structures/HashTable.h"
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

class BannedWordsParser {
  public:
    Self::HashSet<uint64_t> banned_words;
    Self::HashSet<uint64_t> restricted_words;

    BannedWordsParser(Self::string &&banned_words_path, Self::string &&restricted_words_path)
        : banned_words([](const uint64_t a, const uint64_t b) { return a == b; },
                       [](const uint64_t key) { return key; }, 411 * 1.5),
          restricted_words([](const uint64_t a, const uint64_t b) { return a == b; },
                           [](const uint64_t key) { return key; }, 411 * 1.5) {


        FILE *banned_words_file = fopen(banned_words_path.cstr(), "r");
        if (!banned_words_file) {
            throw std::runtime_error(
                ("Unable to open banned words file: " + banned_words_path).cstr());
        }

        FILE *restricted_words_file = fopen(restricted_words_path.cstr(), "r");
        if (!restricted_words_file) {
            throw std::runtime_error(
                ("Unable to open restricted words file: " + restricted_words_path).cstr());
        }

        char buf[100] = {0};

        std::cerr << "Banned Words:" << std::endl;

        while (fgets(buf, sizeof(buf), banned_words_file) != nullptr) {

            Self::string line(buf);
            
            if(line[line.size() - 1] == '\n') {
                line.popBack(); // Remove newline character if present
            }
            
            std::cerr << line.cstr() << std::endl;

            banned_words.insert(strHash(line));

            // Zero out buffer to get rid of residual values
            memset(buf, 0, sizeof(buf));
        }

        std::cerr << "Restricted Words:" << std::endl;

        while (fgets(buf, sizeof(buf), restricted_words_file) != nullptr) {

            Self::string line(buf);
            
            if(line[line.size() - 1] == '\n') {
                line.popBack(); // Remove newline character if present
            }
            
            std::cerr << line.cstr() << std::endl;

            restricted_words.insert(strHash(line));

            // Zero out buffer to get rid of residual values
            memset(buf, 0, sizeof(buf));
        }

        fclose(banned_words_file);
        fclose(restricted_words_file);
    }
};
