// TopN.cpp
// Nicole Hamilton nham@umich.edu

// Given a hashtable, return a dynamically-allocated array
// of pointers to the top N pairs based on their values.
// Caller is responsible for deleting the array.

// Individual pairs are to be C-strings as keys and size_t's
// as values.

#include "TopN.h"
#include "HashTable.h"

using namespace std;
using namespace Self;

using Hash = HashTable<const char *, size_t>;
using Pair = Tuple<const char *, size_t>;

Pair **TopN(Hash *hashtable, int N) {
    // Find the top N pairs based on the values and return
    // as a dynamically-allocated array of pointers.  If there
    // are less than N pairs in the hash, remaining pointers
    // will be null.

    // YOUR CODE HERE

    Pair **pair = new Pair *[N];
    for (size_t i = 0; i < N; i++) {
        pair[i] = nullptr;
    }

    size_t filled = 0;
    size_t min_val = 0;
    for (auto itr = hashtable->begin(); itr != hashtable->end(); ++itr) {
        auto curr_val = itr->value;

        if (filled == N && curr_val <= min_val) {
            continue;
        }

        // Binary search to find insertion point
        size_t lo = 0, hi = filled;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (pair[mid]->value >= curr_val)
                lo = mid + 1;
            else
                hi = mid;
        }

        if (lo < N) {
            size_t end = (filled < N) ? filled : N - 1;
            for (size_t j = end; j > lo; j--) {
                pair[j] = pair[j - 1];
            }
            pair[lo] = itr.operator->();

            if (filled < N)
                filled++;

            if (filled == N) {
                min_val = pair[N - 1]->value;
            }
        }
    }
    return pair;
}
