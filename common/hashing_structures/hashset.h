
#pragma once
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace Self {
    template <typename Key>
    class HashSet {
        using KeyParam = std::conditional_t<std::is_scalar_v<Key>, const Key, const Key &>;
        struct Node {
            Key key;
            uint64_t hash_value;
            Node *next;
            Node(const Key &k, uint64_t h) : key(k), hash_value(h), next(nullptr) {}
            Node(Key &&k, uint64_t h) : key(std::move(k)), hash_value(h), next(nullptr) {}
        };

      public:
        HashSet(bool (*compareEqual)(KeyParam, KeyParam), uint64_t (*hash)(KeyParam),
                size_t numberOfBuckets)
            : numberOfBuckets(numberOfBuckets), uniqueKeys(0), hash(hash),
              compareEqual(compareEqual) {
            buckets = new Node *[numberOfBuckets];
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                buckets[i] = nullptr;
            }
        }

        ~HashSet() {
            clear();
            delete[] buckets;
        }

        HashSet(const HashSet &other)
            : numberOfBuckets(other.numberOfBuckets), uniqueKeys(other.uniqueKeys),
              hash(other.hash), compareEqual(other.compareEqual) {
            buckets = new Node *[numberOfBuckets];
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                buckets[i] = nullptr;
                Node *curr = other.buckets[i];
                Node **ptr = &buckets[i];
                while (curr) {
                    *ptr = new Node(curr->key, curr->hash_value);
                    ptr = &((*ptr)->next);
                    curr = curr->next;
                }
            }
        }

        HashSet &operator=(const HashSet &other) {
            if (this == &other)
                return *this;
            clear();
            delete[] buckets;
            numberOfBuckets = other.numberOfBuckets;
            uniqueKeys = other.uniqueKeys;
            hash = other.hash;
            compareEqual = other.compareEqual;
            buckets = new Node *[numberOfBuckets];
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                buckets[i] = nullptr;
                Node *curr = other.buckets[i];
                Node **ptr = &buckets[i];
                while (curr) {
                    *ptr = new Node(curr->key, curr->hash_value);
                    ptr = &((*ptr)->next);
                    curr = curr->next;
                }
            }
            return *this;
        }

        HashSet(HashSet &&other) noexcept
            : numberOfBuckets(other.numberOfBuckets), uniqueKeys(other.uniqueKeys),
              hash(other.hash), compareEqual(other.compareEqual), buckets(other.buckets) {
            other.buckets = nullptr;
            other.numberOfBuckets = 0;
            other.uniqueKeys = 0;
        }

        HashSet &operator=(HashSet &&other) noexcept {
            if (this == &other)
                return *this;
            clear();
            delete[] buckets;
            numberOfBuckets = other.numberOfBuckets;
            uniqueKeys = other.uniqueKeys;
            hash = other.hash;
            compareEqual = other.compareEqual;
            buckets = other.buckets;
            other.buckets = nullptr;
            other.numberOfBuckets = 0;
            other.uniqueKeys = 0;
            return *this;
        }

        size_t numberOfBuckets;
        size_t uniqueKeys;
        Node **buckets;
        uint64_t (*hash)(KeyParam);
        bool (*compareEqual)(KeyParam, KeyParam);

        void clear() {
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                Node *curr = buckets[i];
                while (curr) {
                    Node *temp = curr;
                    curr = curr->next;
                    delete temp;
                }
                buckets[i] = nullptr;
            }
            uniqueKeys = 0;
        }

        bool insert(Key &&k) {
            uint64_t h = hash(k);
            size_t idx = h % numberOfBuckets;
            Node *curr = buckets[idx];
            while (curr) {
                if (curr->hash_value == h && compareEqual(curr->key, k))
                    return false;
                curr = curr->next;
            }
            Node *n = new Node(std::move(k), h);
            n->next = buckets[idx];
            buckets[idx] = n;
            ++uniqueKeys;
            return true;
        }

        bool insert(const Key &k) { return insert(Key(k)); }

        bool contains(const Key &k) const {
            uint64_t h = hash(k);
            size_t idx = h % numberOfBuckets;
            Node *curr = buckets[idx];
            while (curr) {
                if (curr->hash_value == h && compareEqual(curr->key, k))
                    return true;
                curr = curr->next;
            }
            return false;
        }

        bool erase(const Key &k) {
            uint64_t h = hash(k);
            size_t idx = h % numberOfBuckets;
            Node *curr = buckets[idx];
            Node *prev = nullptr;
            while (curr) {
                if (curr->hash_value == h && compareEqual(curr->key, k)) {
                    if (prev)
                        prev->next = curr->next;
                    else
                        buckets[idx] = curr->next;
                    delete curr;
                    --uniqueKeys;
                    return true;
                }
                prev = curr;
                curr = curr->next;
            }
            return false;
        }

        size_t size() const { return uniqueKeys; }

        void Optimize(double loading = 1.5) {
            size_t desiredSize = static_cast<size_t>(uniqueKeys * loading);
            if (numberOfBuckets >= desiredSize)
                return;
            Node **oldBuckets = buckets;
            buckets = new Node *[desiredSize];
            for (size_t i = 0; i < desiredSize; ++i)
                buckets[i] = nullptr;
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                Node *curr = oldBuckets[i];
                while (curr) {
                    Node *temp = curr->next;
                    size_t idx = curr->hash_value % desiredSize;
                    curr->next = buckets[idx];
                    buckets[idx] = curr;
                    curr = temp;
                }
            }
            delete[] oldBuckets;
            numberOfBuckets = desiredSize;
        }

        class Iterator {
            HashSet *table;
            size_t bucketIndex;
            Node *current;

          public:
            Iterator(HashSet *t, size_t idx, Node *n) : table(t), bucketIndex(idx), current(n) {}
            Iterator() : table(nullptr), bucketIndex(0), current(nullptr) {}
            Key &operator*() {
                assert(current);
                return current->key;
            }
            Key *operator->() {
                assert(current);
                return &current->key;
            }
            Iterator &operator++() {
                if (current)
                    current = current->next;
                while (!current && ++bucketIndex < table->numberOfBuckets) {
                    current = table->buckets[bucketIndex];
                }
                return *this;
            }
            Iterator operator++(int) {
                Iterator tmp = *this;
                ++(*this);
                return tmp;
            }
            bool operator==(const Iterator &rhs) const { return current == rhs.current; }
            bool operator!=(const Iterator &rhs) const { return !(*this == rhs); }
        };

        Iterator begin() {
            for (size_t i = 0; i < numberOfBuckets; ++i) {
                if (buckets[i])
                    return Iterator(this, i, buckets[i]);
            }
            return end();
        }
        Iterator end() { return Iterator(this, numberOfBuckets, nullptr); }
    };

} // namespace Self