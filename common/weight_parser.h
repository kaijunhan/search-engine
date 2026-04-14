#pragma once

#include <stdio.h>
#include <stdlib.h>
#include "StringLib.h"
#include "hashing_structures/HashTable.h"
#include "hashing_structures/Common.h"

class WeightParser
{
public:
    Self::HashTable<Self::string, float> weights;

    WeightParser(Self::string &&weight_path) : weights([](const Self::string &a, const Self::string &b)
                                                      { return a == b; },
                                                      [](const Self::string &key)
                                                      { return strHash(key); }, 128)
    {

        FILE *weight_file = fopen(weight_path.cstr(), "r");

        if (!weight_file)
        {
            throw std::runtime_error(("Unable to open weights files: " + weight_path).cstr());
        }

        char buf[100] = {0};
        char var_name[100] = {0};
        float var_value;

        while (fscanf(weight_file, "%s = %f", var_name, &var_value) != EOF)
        {
            weights.emplace(var_name, var_value);
            // Zero out buffer to get rid of residual values
            memset(var_name, 0, sizeof(buf));
        }

        fclose(weight_file);
    }
};

class BannedWordsParser
{
public:
    Self::HashSet<uint64_t> banned_words;

    BannedWordsParser(Self::string &&banned_words_path) : banned_words(
            [](const uint64_t a, const uint64_t b) { return a == b; },
            [](const uint64_t key) { return key; }, 411*1.5)
    {
        FILE *banned_words_file = fopen(banned_words_path.cstr(), "r");

        if (!banned_words_file)
        {
            throw std::runtime_error(("Unable to open banned words file: " + banned_words_path).cstr());
        }

        char buf[100] = {0};



        while (fgets(buf, sizeof(buf), banned_words_file) != nullptr)
        {
            
            Self::string line(buf);
            size_t word_end = line.find(' ');
            Self::string word1 = line.substr(0, word_end);

            if (word_end == Self::string::npos) {
                banned_words.insert(strHash(word1));
                memset(buf, 0, sizeof(buf));
                continue;
            }

            Self::string word2 = line.substr(word_end + 1, line.size() - word_end - 2);

            auto combine = strHash(word1);
            hash_combine(combine, strHash(word2));

            banned_words.insert(combine);

            // Zero out buffer to get rid of residual values
            memset(buf, 0, sizeof(buf));
            
        }

        fclose(banned_words_file);
    }


};
