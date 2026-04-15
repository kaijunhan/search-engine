#pragma once

#include "HashTable.h"
#include <cstddef>

class LRUShingleCache {
  public:
    static constexpr auto max_cache_size = 1e+6;
    static constexpr auto load_factor = 1.5;

    struct Node {
        uint64_t key;
        Node *prev = nullptr;
        Node *next = nullptr;

        Node(const uint64_t hash) : key(hash) {};
    };

    explicit LRUShingleCache(size_t cache_size = max_cache_size)
        : table([](const uint64_t a, const uint64_t b) { return a == b; },
                [](const uint64_t key) -> uint64_t { return key; }, cache_size *load_factor),
          curr_size(0), max_size(cache_size) {}

    ~LRUShingleCache() {
        Node *curr = head;
        while (curr) {
            Node *next = curr->next;
            delete curr;
            curr = next;
        }
    }

    bool contains(const uint64_t hash) const { return table.Find(hash) != nullptr; }

    void updateLimit(size_t new_size) {
        max_size = new_size;
        while (curr_size > max_size) {
            evictLRU();
        }
    }

    void insert(const uint64_t hash) {
        auto *entry = table.Find(hash);
        if (entry) {
            erase(hash);
        } else if (curr_size >= max_size) {
            evictLRU();
        }

        Node *node = new Node(hash);
        pushFront(node);
        table[hash] = node;
        ++curr_size;
    }

    bool erase(const uint64_t hash) {
        auto *entry = table.Find(hash);
        if (entry == nullptr) {
            return false;
        }

        Node *node = entry->value;
        if (node->prev) {
            node->prev->next = node->next;
        } else {
            head = node->next;
        }
        if (node->next) {
            node->next->prev = node->prev;
        } else {
            tail = node->prev;
        }
        table.erase(hash);
        delete node;
        --curr_size;
        return true;
    }

    size_t size() const { return curr_size; }

  private:
    Self::HashTable<uint64_t, Node *> table;
    size_t curr_size;
    size_t max_size;

    Node *head = nullptr;
    Node *tail = nullptr;

    void pushFront(Node *node) {
        node->prev = nullptr;
        node->next = head;
        if (head) {
            head->prev = node;
        }
        head = node;
        if (!tail) {
            tail = node;
        }
    }

    void moveToFront(Node *node) {
        if (node == head) {
            return;
        }
        if (node->prev) {
            node->prev->next = node->next;
        }
        if (node->next) {
            node->next->prev = node->prev;
        }
        if (node == tail) {
            tail = node->prev;
        }
        node->prev = nullptr;
        node->next = head;
        if (head) {
            head->prev = node;
        }
        head = node;
    }

    void evictLRU() {
        if (!tail) {
            return;
        }
        erase(tail->key);
    }
};
