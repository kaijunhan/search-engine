// Common code used by the various hashing sample applications.
#include "Common.h"
#include "HashTable.h"
#include <cstring>
#include <fstream>
#include <iostream>

using namespace std;
using namespace Self;

// -v (verbose) command line option instantiation and
// initial value.

bool optVerbose = false;

uint64_t strHash(const char *key) {
    // https://zimbry.blogspot.com/2011/09/better-bit-mixing-improving-on.html
    const uint8_t *data = reinterpret_cast<const uint8_t *>(key);
    uint64_t h = 525201411107845655ULL;
    while (*data) {
        h ^= *data++;
        h *= 0x5851f42d4c957f2dULL;
        h ^= h >> 33;
    }
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h;
}

uint64_t strHash(const Self::string_view key) {
    uint64_t h = 525201411107845655ULL;
    for (auto it = key.begin(); it != key.end(); ++it) {
        h ^= static_cast<uint8_t>(*it);
        h *= 0x5851f42d4c957f2dULL;
        h ^= h >> 33;
    }
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h;
}

uint64_t strHash(const Self::string_view key1, const Self::string_view key2) {
    uint64_t h = 525201411107845655ULL;

    for (auto it = key1.begin(); it != key1.end(); ++it) {
        h ^= static_cast<uint8_t>(*it);
        h *= 0x5851f42d4c957f2dULL;
        h ^= h >> 33;
    }

    for (auto it = key2.begin(); it != key2.end(); ++it) {
        h ^= static_cast<uint8_t>(*it);
        h *= 0x5851f42d4c957f2dULL;
        h ^= h >> 33;
    }

    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;

    return h;
}

void hash_combine(uint64_t &seed, uint64_t value) {
    seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 12) + (seed >> 4);
}

bool CompareEqual(const char *word1, const char *word2) {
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

uint64_t strHash(const Self::string &key) { return strHash(static_cast<const char *>(key.cstr())); }

bool CompareEqual(const Self::string &word1, const Self::string &word2) {
    return CompareEqual(word1.cstr(), word2.cstr());
}

using Hash = HashTable<const char *, size_t>;
using Pair = Tuple<const char *, size_t>;

// Build a HashTable of strings and numbers of occurrences, given a vector
// of strings representing the words.  You may assume the vector and the
// strings will not be changed during the lifetime of the Hash.

// You may add additional parameters but they must have defaults in
// Common.h.

// Caller is responsible for deleting the Hash.

Hash *BuildHashTable(const Self::vector<Self::string> &words, uint64_t (*hash)(const char *key)) {
    // YOUR CODE HERE
    Hash *h = new Hash(&CompareEqual, hash, 4096);

    for (const Self::string &word : words) {
        Pair *pair = h->Find(word.cstr(), 0);
        ++(pair->value);
    }

    return h;
}

// Collect words read from a file specified on the command line
// as either individual word or whole lines in a vector of
// strings.  Return the index of the last argv word consumed.

int CollectWordsIn(int argc, char **argv, Self::vector<Self::string> &words) {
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

    Self::string word;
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
