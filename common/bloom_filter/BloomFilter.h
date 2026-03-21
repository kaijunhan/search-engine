#pragma once

#include "Common.h"
#include "StringLib.h"
#include <cmath>
#include <cstdint>
#include <vector>

class Bloomfilter {
  public:
    Bloomfilter(int num_objects, double false_positive_rate);

    void insert(const Self::string &s);

    bool contains(const Self::string &s);

  private:
    std::vector<bool> data; // use std since this gets optimized to a bitset
    uint32_t num_hash_func;

    inline size_t size_est(int num_obj, double false_positive_rate) {
        static double denom = pow(log(2), 2);
        return -num_obj * log(false_positive_rate) / denom;
    }

    inline std::pair<uint64_t, uint64_t> doubleHash(const Self::string &datum) {
        uint64_t h1 = strHash(datum);
        uint64_t h2 = h1 ^ 0xdeadbeefcafebabeULL;
        h2 ^= h2 >> 33;
        h2 *= 0xc4ceb9fe1a85ec53ULL;
        h2 ^= h2 >> 33;
        return {h1, h2};
    }
};