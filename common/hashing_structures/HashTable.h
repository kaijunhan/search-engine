// Simple hash table template.

// Nicole Hamilton  nham@umich.edu

#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>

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
      public:
        using KeyParam = std::conditional_t<std::is_scalar_v<Key>, Key,
                                            const Key &>; // simple types like ptrs, int, etc. use
                                                          // Key, complex types use const Key &

        Tuple<Key, Value> *Find(const Key &k, Value initialValue) {
            // Search for the key k and return a pointer to the
            // ( key, value ) entry.  If the key is not already
            // in the hash, add it with the initial value.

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

        HashTable(bool (*compareEqual)(const KeyParam, const KeyParam),
                  uint64_t (*hash)(const KeyParam), size_t numberOfBuckets) {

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

            HashTable *table;
            size_t bucketIndex;
            Bucket<Key, Value> *currentBucket;

            Iterator(HashTable *table, size_t bucket, Bucket<Key, Value> *b) {

                this->currentBucket = b;
                this->table = table;
                bucketIndex = bucket;
            }

          public:
            Iterator() : Iterator(nullptr, 0, nullptr) {}

            ~Iterator() {}

            Tuple<Key, Value> &operator*() {

                assert(currentBucket != nullptr);
                return currentBucket->tuple;
            }

            Tuple<Key, Value> *operator->() const {

                assert(currentBucket != nullptr);
                return &(currentBucket->tuple);
            }

            // Prefix ++
            Iterator &operator++() // return by reference
            {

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

                Iterator temp = *this;
                ++(*this);
                return temp;
            }

            bool operator==(const Iterator &rhs) const {

                return this->currentBucket == rhs.currentBucket;
            }

            bool operator!=(const Iterator &rhs) const { return !(*this == rhs); }
        };

        Iterator begin() {

            auto curr = this->buckets[0];
            int idx = 0;
            auto num_buckets = this->numberOfBuckets;
            while (curr == nullptr && idx < num_buckets) {
                curr = this->buckets[idx++];
            }
            return Iterator(this, idx - 1, curr);
        }

        Iterator end() { return Iterator(this, numberOfBuckets, nullptr); }

        Iterator begin() const {

            auto curr = this->buckets[0];
            int idx = 0;
            auto num_buckets = this->numberOfBuckets;
            while (curr == nullptr && idx < num_buckets) {
                curr = this->buckets[idx++];
            }
            return Iterator(this, idx - 1, curr);
        }

        Iterator end() const { return Iterator(this, numberOfBuckets, nullptr); }

      private:
        size_t numberOfBuckets;
        size_t uniqueKeys;

        Bucket<Key, Value> **buckets;

        uint64_t (*hash)(KeyParam);
        bool (*compareEqual)(KeyParam, KeyParam);

        friend class Iterator;
        friend class HashBlob;
        friend class GenericHashBlob;
    };
} // namespace Self