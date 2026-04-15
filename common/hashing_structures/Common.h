#pragma once
// Common code used by the various hashing sample applications.

#include "../string_lib/StringLib.h"
#include "../vector_lib/VectorLib.h"
#include "HashTable.h"
#include <cstdint>

// You may define additional helper routines here and in
// Common.cpp.

// YOUR CODE HERE
uint64_t strHash(const char *key);
uint64_t strHash(const Self::string &key);
uint64_t strHash(const Self::string_view key);
uint64_t strHash(const Self::string &key1, const Self::string &key2);
void hash_combine(uint64_t &seed, uint64_t value);

bool CompareEqual(const char *word1, const char *word2);
bool CompareEqual(const Self::string &word1, const Self::string &word2);

template<typename T>
static bool basicEqual(const T a, const T b) { return a == b; }
static uint64_t echoHash(const uint64_t a) { return a; }

// Build a HashTable of strings and numbers of occurrences, given a vector
// of strings representing the words.  You may assume the vector and the
// strings will not be changed during the lifetime of the Hash.

// You may add a default for the hash function.

// Caller is responsible for deleting the Hash.

Self::HashTable<const char *, size_t> *BuildHashTable(const Self::vector<Self::string> &words,
                                                      uint64_t (*hash)(const char *key) = strHash);

// Collect words read from a file specified on the command line
// as either individual word or whole lines in a vector of
// strings.  Return the index of the last argv word consumed.

int CollectWordsIn(int argc, char **argv, Self::vector<Self::string> &words);

// -v (verbose) command line option.

extern bool optVerbose;