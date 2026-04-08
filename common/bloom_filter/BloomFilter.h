#pragma once

#include "Common.h"
#include "StringLib.h"
#include "VectorLib.h"
#include <cmath>
#include <cstdint>

class Bloomfilter {
  public:
    inline static const uint32_t MAGIC_NUM = 0xABCD0123;

    Bloomfilter(int num_objects, double false_positive_rate);

    Bloomfilter(const Self::string &filepath, int num_objects);

    bool load(const Self::string &filepath);

    void insert(const Self::string &s);

    bool contains(const Self::string &s);

    void combine(const Bloomfilter &other);

    void clear();

    uint32_t count();

    /**
     * Disk layout:
     * uint32_t MAGIC_NUM
     * int intended objs
     * uint32_t num_hash_func
     * size_t _num_bits
     * size_t num_entries
     * all the bits of data, packed into uint64_t
     */
    void write(const Self::string &filepath);

  private:
    size_t _num_bits;
    uint32_t num_hash_func;
    uint32_t num_entries;
    int num_obj;
    // we pack data into uint64_t and provide get/set functions
    // each entry in data holds 64 entries
    // provides more control and easier to read/write to disk
    Self::vector<uint64_t> data;
    void setBit(size_t bit) { data[bit >> 6] |= (1ULL << (bit & 0x3F)); }
    bool getBit(size_t bit) const { return (data[bit >> 6] >> (bit & 0x3F)) & 1; }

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