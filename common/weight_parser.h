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
