#include "BloomFilter.h"

Bloomfilter::Bloomfilter(int num_objects, double false_positive_rate)
    : data(size_est(num_objects, false_positive_rate)),
      num_hash_func((data.size() * log(2)) / num_objects) {}

void Bloomfilter::insert(const Self::string &s) {
    const auto [h1, h2] = doubleHash(s);
    for (uint32_t i = 0; i < num_hash_func; ++i) {
        data[(h1 + (i * h2)) % data.size()] = true;
    }
}

bool Bloomfilter::contains(const Self::string &s) {
    const auto [h1, h2] = doubleHash(s);
    for (uint32_t i = 0; i < num_hash_func; ++i) {
        if (!data[(h1 + (i * h2)) % data.size()]) {
            return false;
        }
    }
    return true;
}