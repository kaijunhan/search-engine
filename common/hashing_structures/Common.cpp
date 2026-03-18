// Common code used by the various hashing sample applications.

// Nicole Hamilton nham@umich.edu

#include "Common.h"
#include "HashTable.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

using namespace std;
using namespace Self;

// -v (verbose) command line option instantiation and
// initial value.

bool optVerbose = false;

// You may define additional helper routines here and in
// Common.h.

// YOUR CODE HERE
uint64_t strHash(const char *const &key) {
    uint64_t hash = 5381;
    auto cptr = key;
    while (*cptr != '\0') {
        char c = *cptr++;
        hash = ((hash << 5) + hash) + c; // hash * 33 + c
    }
    return hash;
}

bool CompareEqual(const char *const &word1, const char *const &word2) {
    const char *p1 = word1;
    const char *p2 = word2;
    while (*p1 != '\0' && *p2 != '\0') {
        if (*p1 != *p2) {
            return false;
        }
        p1++;
        p2++;
    }
    if (*p1 == '\0' && *p2 == '\0') {
        return true;
    }
    return false;
}

uint64_t strHash(const string &key) {
    uint64_t hash = 5381;
    for (char c : key) {
        hash = ((hash << 5) + hash) + c; // hash * 33 + c
    }
    return hash;
}

bool CompareEqual(const string &word1, const string &word2) { return word1 == word2; }

using Hash = HashTable<const char *, size_t>;
using Pair = Tuple<const char *, size_t>;

// Build a HashTable of strings and numbers of occurrences, given a vector
// of strings representing the words.  You may assume the vector and the
// strings will not be changed during the lifetime of the Hash.

// You may add additional parameters but they must have defaults in
// Common.h.

// Caller is responsible for deleting the Hash.

Hash *BuildHashTable(const Self::vector<string> &words, uint64_t (*hash)(const char *const &key)) {
    // YOUR CODE HERE
    Hash *h = new Hash(&CompareEqual, hash, 4096);

    for (const string &word : words) {
        Pair *pair = h->Find(word.c_str(), 0);
        ++(pair->value);
    }

    return h;
}

// Collect words read from a file specified on the command line
// as either individual word or whole lines in a vector of
// strings.  Return the index of the last argv word consumed.

int CollectWordsIn(int argc, char **argv, Self::vector<string> &words) {
    bool optLines = false;

    assert(argc > 1);

    int i;
    char *p;

    for (i = 1; i < argc && *(p = argv[i]) == '-'; i++)
        while (*++p)
            switch (*p) {
            case 'L':
                optLines = true;
                break;
            case 'v':
            case 'V':
                optVerbose = true;
            }

    // Open wordsin.txt

    assert(i < argc);

    ifstream wordsin(argv[i]);

    assert(wordsin.is_open());

    string word;
    size_t sumLengths = 0;

    if (optLines)
        while (!wordsin.eof()) {
            getline(wordsin, word);
            if (word != "") {
                words.pushBack(word);
                sumLengths += word.size();
            }
        }
    else
        while (wordsin >> word) {
            words.pushBack(word);
            sumLengths += word.size();
        }

    wordsin.close();

    if (optVerbose) {
        size_t numberOfTokens = words.size();
        cout << "Number of tokens = " << numberOfTokens << endl;
        cout << "Total characters = " << sumLengths << endl;
        cout << "Average token length = " << (double)sumLengths / (double)numberOfTokens
             << " characters" << endl
             << endl;
    }

    return i;
}
