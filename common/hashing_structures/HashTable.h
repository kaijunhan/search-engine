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
        template <typename... Args>
        Tuple(const Key &k, Args &&...args) : key(k), value(std::forward<Args>(args)...) {}
    };

    template <typename Key, typename Value>
    class Bucket {
      public:
        Bucket *next;
        uint64_t hashValue;
        Tuple<Key, Value> tuple;

        Bucket(const Key &k, uint64_t h, Value v)
            : tuple(k, std::move(v)), next(nullptr), hashValue(h) {}
        template <typename... Args>
        Bucket(const Key &k, uint64_t h, Args &&...args)
            : tuple(k, std::forward<Args>(args)...), next(nullptr), hashValue(h) {}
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

        template <typename... Args>
        Tuple<Key, Value> *emplace(const Key &k, Args &&...args) {
            uint64_t original_hash = hash(k);
            uint64_t bucket = original_hash % numberOfBuckets;

            if (buckets[bucket] == nullptr) {
                buckets[bucket] =
                    new Bucket<Key, Value>(k, original_hash, std::forward<Args>(args)...);
                uniqueKeys++;
                return &(buckets[bucket]->tuple);
            }

            Bucket<Key, Value> *curr = buckets[bucket];
            while (curr != nullptr) {
                if (original_hash == curr->hashValue && compareEqual(curr->tuple.key, k))
                    return &(curr->tuple); // already exists
                if (curr->next == nullptr) {
                    curr->next =
                        new Bucket<Key, Value>(k, original_hash, std::forward<Args>(args)...);
                    uniqueKeys++;
                    return &(curr->next->tuple);
                }
                curr = curr->next;
            }
            return nullptr;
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

        bool erase(const Key &k) {
            if (numberOfBuckets == 0 || buckets == nullptr) {
                return false;
            }

            const uint64_t bucket_hash = hash(k);
            const uint64_t bucket_idx = bucket_hash % numberOfBuckets;

            Bucket<Key, Value> *curr = buckets[bucket_idx];
            Bucket<Key, Value> *prev = nullptr;
            while (curr != nullptr) {
                if (curr->hashValue == bucket_hash && compareEqual(curr->tuple.key, k)) {
                    if (prev == nullptr) {
                        buckets[bucket_idx] = curr->next;
                    } else {
                        prev->next = curr->next;
                    }
                    delete curr;
                    --uniqueKeys;
                    return true;
                }
                prev = curr;
                curr = curr->next;
            }
            return false;
        }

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

        void clear() {
            for (size_t i = 0; i < numberOfBuckets; i++) {
                auto curr = buckets[i];
                while (curr) {
                    auto temp = curr;
                    curr = curr->next;
                    delete temp;
                }
                buckets[i] = nullptr;
            }
            uniqueKeys = 0;
        }

        size_t size() const { return uniqueKeys; }

        ~HashTable() {
            clear();
            delete[] buckets;
        }

        HashTable(const HashTable &other)
            : numberOfBuckets(other.numberOfBuckets), uniqueKeys(other.uniqueKeys),
              hash(other.hash), compareEqual(other.compareEqual) {
            buckets = new Bucket<Key, Value> *[numberOfBuckets];
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                buckets[i] = nullptr;
                Bucket<Key, Value> *src = other.buckets[i];
                Bucket<Key, Value> **dst = &buckets[i];
                while (src != nullptr) {
                    *dst = new Bucket<Key, Value>(src->tuple.key, src->hashValue, src->tuple.value);
                    dst = &(*dst)->next;
                    src = src->next;
                }
            }
        }

        HashTable &operator=(const HashTable &other) {
            if (this == &other)
                return *this;
            clear();
            delete[] buckets;

            numberOfBuckets = other.numberOfBuckets;
            uniqueKeys = other.uniqueKeys;
            hash = other.hash;
            compareEqual = other.compareEqual;

            buckets = new Bucket<Key, Value> *[numberOfBuckets];
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                buckets[i] = nullptr;
                Bucket<Key, Value> *src = other.buckets[i];
                Bucket<Key, Value> **dst = &buckets[i];
                while (src != nullptr) {
                    *dst = new Bucket<Key, Value>(src->tuple.key, src->hashValue, src->tuple.value);
                    dst = &(*dst)->next;
                    src = src->next;
                }
            }
            return *this;
        }

        HashTable(HashTable &&other) noexcept
            : numberOfBuckets(other.numberOfBuckets), uniqueKeys(other.uniqueKeys),
              buckets(other.buckets), hash(other.hash), compareEqual(other.compareEqual) {
            other.buckets = nullptr;
            other.numberOfBuckets = 0;
            other.uniqueKeys = 0;
        }

        HashTable &operator=(HashTable &&other) noexcept {
            if (this == &other)
                return *this;
            clear();
            delete[] buckets;

            numberOfBuckets = other.numberOfBuckets;
            uniqueKeys = other.uniqueKeys;
            buckets = other.buckets;
            hash = other.hash;
            compareEqual = other.compareEqual;

            other.buckets = nullptr;
            other.numberOfBuckets = 0;
            other.uniqueKeys = 0;
            return *this;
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
                    currentBucket = nullptr;
                    while (bucketIndex < table->numberOfBuckets) {
                        if (table->buckets[bucketIndex] != nullptr) {
                            currentBucket = table->buckets[bucketIndex];
                            break;
                        }
                        bucketIndex++;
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
            for (size_t idx = 0; idx < numberOfBuckets; ++idx) {
                if (buckets[idx] != nullptr) {
                    return Iterator(this, idx, buckets[idx]);
                }
            }
            return end();
        }

        Iterator end() { return Iterator(this, numberOfBuckets, nullptr); }

        Iterator begin() const {
            for (size_t idx = 0; idx < numberOfBuckets; ++idx) {
                if (buckets[idx] != nullptr) {
                    return Iterator(this, idx, buckets[idx]);
                }
            }
            return end();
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