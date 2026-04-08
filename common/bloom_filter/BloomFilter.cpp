#include "BloomFilter.h"
#include "StringLib.h"
#include <stdexcept>

Bloomfilter::Bloomfilter(int num_objects, double false_positive_rate)
    : _num_bits(size_est(num_objects, false_positive_rate)),
      num_hash_func((_num_bits * log(2)) / num_objects), num_entries(0), num_obj(num_objects),
      data((_num_bits + 63) / 64) {}

Bloomfilter::Bloomfilter(const Self::string &filepath, int num_objects) : num_obj(num_objects) {
    load(filepath);
}

bool Bloomfilter::load(const Self::string &filepath) {
    FILE *f = fopen(filepath.cstr(), "rb");
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    uint32_t magic;
    fread(&magic, sizeof(uint32_t), 1, f);
    if (magic != MAGIC_NUM) {
        fclose(f);
        throw std::runtime_error(("Invalid or incomplete bloom filter file: " + filepath).cstr());
    }
    int _num_obj;
    fread(&_num_obj, sizeof(int), 1, f);
    if (_num_obj != num_obj) {
        fclose(f);
        throw std::runtime_error(("Incompatible bloom sizes, disk=" + Self::to_string(_num_obj) +
                                  ", curr=" + Self::to_string(num_obj) + " filepath: " + filepath)
                                     .cstr());
    }
    fread(&num_hash_func, sizeof(uint32_t), 1, f);
    fread(&_num_bits, sizeof(size_t), 1, f);
    fread(&num_entries, sizeof(uint32_t), 1, f);

    size_t num_words = (_num_bits + 63) / 64;
    data.resize(num_words);
    fread(data.data(), sizeof(uint64_t), num_words, f);
    fclose(f);
    return true;
}

void Bloomfilter::insert(const Self::string &s) {
    const auto [h1, h2] = doubleHash(s);
    size_t curr_bit;
    for (uint32_t i = 0; i < num_hash_func; ++i) {
        curr_bit = (h1 + (i * h2)) % _num_bits;
        setBit(curr_bit);
    }
    ++num_entries;
}

bool Bloomfilter::contains(const Self::string &s) {
    const auto [h1, h2] = doubleHash(s);
    size_t curr_bit;
    for (uint32_t i = 0; i < num_hash_func; ++i) {
        curr_bit = (h1 + (i * h2)) % _num_bits;
        if (!getBit(curr_bit)) {
            return false;
        }
    }
    return true;
}

void Bloomfilter::combine(const Bloomfilter &other) {
    assert(other.data.size() == data.size());
    assert(other.num_hash_func == num_hash_func);
    for (size_t i = 0; i < data.size(); ++i) {
        data[i] |= other.data[i];
    }
    num_entries += other.num_entries;
}

void Bloomfilter::write(const Self::string &filepath) {
    FILE *f = fopen(filepath.cstr(), "wb");
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    uint32_t placeholder = 0;
    fwrite(&placeholder, sizeof(uint32_t), 1, f);
    fwrite(&num_obj, sizeof(int), 1, f);
    fwrite(&num_hash_func, sizeof(uint32_t), 1, f);
    fwrite(&_num_bits, sizeof(size_t), 1, f);
    fwrite(&num_entries, sizeof(uint32_t), 1, f);
    fwrite(data.data(), sizeof(uint64_t), data.size(), f);
    fclose(f);

    // committing write
    FILE *commit = fopen(filepath.cstr(), "r+b");
    if (!commit) {
        throw std::runtime_error(("Failed to open file for commit: " + filepath).cstr());
    }
    fwrite(&MAGIC_NUM, sizeof(uint32_t), 1, commit);
    fclose(commit);
}

void Bloomfilter::clear() {
    for (auto &d : data) {
        d = 0;
    }
}

uint32_t Bloomfilter::count() { return num_entries; }