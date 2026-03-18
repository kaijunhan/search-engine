#pragma once
// Common code used by the various hashing sample applications.

// Nicole Hamilton  nham@umich.edu

#include "HashTable.h"
#include "VectorLib.h"
#include <cstdint>
#include <string>

// You may define additional helper routines here and in
// Common.cpp.

// YOUR CODE HERE
uint64_t strHash(const char *const &key);
uint64_t strHash(const std::string &key);

bool CompareEqual(const char *const &word1, const char *const &word2);
bool CompareEqual(const std::string &word1, const std::string &word2);

// Build a HashTable of strings and numbers of occurrences, given a vector
// of strings representing the words.  You may assume the vector and the
// strings will not be changed during the lifetime of the Hash.

// You may add a default for the hash function.

// Caller is responsible for deleting the Hash.

Self::HashTable<const char *, size_t> *
BuildHashTable(const Self::vector<std::string> &words,
               uint64_t (*hash)(const char *const &key) = strHash);

// Collect words read from a file specified on the command line
// as either individual word or whole lines in a vector of
// strings.  Return the index of the last argv word consumed.

int CollectWordsIn(int argc, char **argv, Self::vector<std::string> &words);

// -v (verbose) command line option.

extern bool optVerbose;