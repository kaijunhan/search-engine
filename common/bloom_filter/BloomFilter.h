#pragma once

#include "../string_lib/StringLib.h"
#include "Common.h"
#include <cmath>
#include <cstdint>
#include <vector>

class Bloomfilter {
  public:
    Bloomfilter(int num_objects, double false_positive_rate)
        : data(size_est(num_objects, false_positive_rate)),
          num_hash_func((data.size() * log(2)) / num_objects) {
        // Determine the size of bits of our data vector, and resize.

        // Determine number of hash functions to use.
    }

    void insert(const Self::string &s) {
        // Hash the string into two unique hashes.
        const auto [h1, h2] = doubleHash(s);
        // Use double hashing to get unique bit, and repeat for each hash function.
        for (uint32_t i = 0; i < num_hash_func; ++i) {
            data[(h1 + (i * h2)) % data.size()] = true;
        }
    }

    bool contains(const Self::string &s) {
        // Hash the string into two unqiue hashes.
        const auto [h1, h2] = doubleHash(s);
        // Use double hashing to get unique bit, and repeat for each hash function.
        // If bit is false, we know for certain this unique string has not been inserted.

        // If all bits were true, the string is likely inserted, but false positive is possible.
        for (uint32_t i = 0; i < num_hash_func; ++i) {
            if (!data[(h1 + (i * h2)) % data.size()]) {
                return false;
            }
        }
        return true;
    }

  private:
    // Add any private member variables that may be neccessary.
    std::vector<bool> data; // use std since this gets optimized to a bitset
    uint32_t num_hash_func;

    size_t size_est(int num_obj, double false_positive_rate) {
        static double denom = pow(log(2), 2);
        return -num_obj * log(false_positive_rate) / denom;
    }

    std::pair<uint64_t, uint64_t> doubleHash(const Self::string &datum) {
        uint64_t h1 = strHash(datum);
        uint64_t h2 = h1 ^ 0xdeadbeefcafebabeULL;
        h2 ^= h2 >> 33;
        h2 *= 0xc4ceb9fe1a85ec53ULL;
        h2 ^= h2 >> 33;
        return {h1, h2};
    }
};