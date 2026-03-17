// Simple hash table template.

// Nicole Hamilton  nham@umich.edu

#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>

// using std::size_t;

// You may add additional members or helper functions.

namespace Self {

    class HashBlob;
    class GenericHashBlob;

    template <typename Key, typename Value>
    class Tuple {
      public:
        Key key;
        Value value;

        Tuple(const Key &k, Value v) : key(k), value(std::move(v)) {}
    };

    template <typename Key, typename Value>
    class Bucket {
      public:
        Bucket *next;
        uint64_t hashValue;
        Tuple<Key, Value> tuple;

        Bucket(const Key &k, uint64_t h, Value v)
            : tuple(k, std::move(v)), next(nullptr), hashValue(h) {}
    };

    template <typename Key, typename Value>
    class HashTable {
      private:
        Bucket<Key, Value> **buckets; // this is a way to declare an array of pointers
        size_t numberOfBuckets;

        uint64_t (*hash)(const Key); // this is a pointer to a function that takes a
                                     // Key and returns a uint64_t
        bool (*compareEqual)(const Key,
                             const Key); // points to a function that returns true if
                                         // two arguments are equal
        size_t uniqueKeys;

        friend class Iterator;
        friend class HashBlob;
        friend class GenericHashBlob;

      public:
        Tuple<Key, Value> *Find(const Key &k, Value initialValue) {
            // Search for the key k and return a pointer to the
            // ( key, value ) entry.  If the key is not already
            // in the hash, add it with the initial value.

            // YOUR CODE HERE
            uint64_t original_hash = hash(k);
            uint64_t bucket = original_hash % numberOfBuckets;

            if (buckets[bucket] == nullptr) {
                buckets[bucket] = new Bucket<Key, Value>(k, original_hash, std::move(initialValue));
                uniqueKeys++;

                return &(buckets[bucket]->tuple);
            }

            Bucket<Key, Value> *curr = buckets[bucket];

            while (curr != nullptr) {
                if (original_hash == curr->hashValue) {
                    if (compareEqual(curr->tuple.key, k))
                        return &(curr->tuple);
                }
                if (curr->next == nullptr) { // End of list, so we need to add a new value
                    curr->next = new Bucket<Key, Value>(k, original_hash, std::move(initialValue));
                    uniqueKeys++;
                    return &(curr->next->tuple);
                }
                curr = curr->next;
            }

            return &(curr->tuple);
        }

        Tuple<Key, Value> *Find(const Key &k) const {
            // Search for the key k and return a pointer to the
            // ( key, value ) entry.  If the key is not already
            // in the hash, return nullptr.

            // YOUR CODE HERE
            uint64_t bucketHash = hash(k);
            uint64_t hash_idx = bucketHash % numberOfBuckets;
            auto curr = buckets[hash_idx];
            while (curr != nullptr) {
                if (bucketHash == curr->hashValue) {
                    if (compareEqual(curr->tuple.key, k))
                        break;
                }
                curr = curr->next;
            }
            if (curr == nullptr) {
                return nullptr;
            } else
                return &(curr->tuple);
        }

        Value &operator[](const Key &k) { return Find(k, Value())->value; }

        void Optimize(double loading = 1.5) {
            // Grow or shrink the table as appropriate once we know the loading. A
            // goodrule of thumb is that the table size should be at least 1.5x the
            // number of unique keys.

            // YOUR CODE HERE

            auto desiredSize = static_cast<size_t>(uniqueKeys * loading);

            if (numberOfBuckets >= desiredSize)
                return;

            auto oldBuckets = buckets;
            buckets = new Bucket<Key, Value> *[desiredSize];
            for (size_t i = 0; i < desiredSize; i++) {
                buckets[i] = nullptr;
            }
            for (size_t i = 0; i < numberOfBuckets; i++) {
                auto curr = oldBuckets[i];
                while (curr) {
                    auto temp = curr->next;
                    uint64_t newBucketHash = curr->hashValue % desiredSize;
                    if (buckets[newBucketHash] == nullptr) {
                        buckets[newBucketHash] = curr;
                        buckets[newBucketHash]->next = nullptr;
                    } else {
                        auto temp = buckets[newBucketHash];
                        buckets[newBucketHash] = curr;
                        buckets[newBucketHash]->next = temp;
                    }
                    curr = temp;
                }
            }
            delete[] oldBuckets;
            numberOfBuckets = desiredSize;
        }

        // size_t GetNumberOfBuckets() const { return numberOfBuckets; }
        size_t GetUniqueKeys() const { return uniqueKeys; }

        // Your constructor may add defaults for arguments to the
        // constructor.  The compareEqual function should return
        // true if the keys are equal.  The hash function should
        // return a 64-bit value.

        HashTable(bool (*compareEqual)(const Key, const Key), uint64_t (*hash)(const Key),
                  size_t numberOfBuckets) {
            // YOUR CODE HERE
            this->compareEqual = compareEqual;
            this->hash = hash;
            this->numberOfBuckets = numberOfBuckets;
            uniqueKeys = 0;
            buckets = new Bucket<Key, Value> *[numberOfBuckets];
            for (size_t i = 0; i < numberOfBuckets; i++) {
                buckets[i] = nullptr;
            }
        }

        ~HashTable() {
            // YOUR CODE HERE
            for (int i = 0; i < numberOfBuckets; i++) {
                auto curr = buckets[i];
                while (curr) {
                    auto temp = curr;
                    curr = curr->next;
                    delete temp;
                }
            }
            delete[] buckets;
        }

        class Iterator {
          private:
            friend class HashTable;

            // YOUR CODE HERE
            HashTable *table;
            size_t bucketIndex;
            Bucket<Key, Value> *currentBucket;

            Iterator(HashTable *table, size_t bucket, Bucket<Key, Value> *b) {
                // YOUR CODE HERE
                this->currentBucket = b;
                this->table = table;
                bucketIndex = bucket;
            }

          public:
            Iterator() : Iterator(nullptr, 0, nullptr) {}

            ~Iterator() {}

            Tuple<Key, Value> &operator*() {
                // YOUR CODE HERE
                assert(currentBucket != nullptr);
                return currentBucket->tuple;
            }

            Tuple<Key, Value> *operator->() const {
                // YOUR CODE HERE
                assert(currentBucket != nullptr);
                return &(currentBucket->tuple);
            }

            // Prefix ++
            Iterator &operator++() // return by reference
            {
                // YOUR CODE HERE
                if (currentBucket->next != nullptr) {
                    currentBucket = currentBucket->next;
                } else {
                    bucketIndex++;
                    currentBucket = table->buckets[bucketIndex];
                    while (currentBucket == nullptr && bucketIndex < table->numberOfBuckets) {
                        bucketIndex++;
                        if (bucketIndex < table->numberOfBuckets) {
                            currentBucket = table->buckets[bucketIndex];
                        }
                    }
                }
                return *this;
            }

            // Postfix ++
            Iterator operator++(int) // return by value
            {
                // YOUR CODE HERE
                Iterator temp = *this;
                ++(*this);
                return temp;
            }

            bool operator==(const Iterator &rhs) const {
                // YOUR CODE HERE
                return this->currentBucket == rhs.currentBucket;
            }

            bool operator!=(const Iterator &rhs) const {
                // YOUR CODE HERE
                return !(*this == rhs);
            }
        };

        Iterator begin() {
            // YOUR CODE HERE
            auto curr = this->buckets[0];
            int idx = 0;
            auto num_buckets = this->numberOfBuckets;
            while (curr == nullptr && idx < num_buckets) {
                curr = this->buckets[idx++];
            }
            return Iterator(this, idx - 1, curr);
        }

        Iterator end() {
            // YOUR CODE HERE
            return Iterator(this, numberOfBuckets, nullptr);
        }

        Iterator begin() const {
            // YOUR CODE HERE
            auto curr = this->buckets[0];
            int idx = 0;
            auto num_buckets = this->numberOfBuckets;
            while (curr == nullptr && idx < num_buckets) {
                curr = this->buckets[idx++];
            }
            return Iterator(this, idx - 1, curr);
        }

        Iterator end() const {
            // YOUR CODE HERE
            return Iterator(this, numberOfBuckets, nullptr);
        }
    };
} // namespace Self