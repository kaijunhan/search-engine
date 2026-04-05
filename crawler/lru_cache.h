#pragma once

#include "Common.h"
#include "HashTable.h"
#include "StringLib.h"
#include "lock.h"
#include <concepts>
#include <cstddef>

template <typename T>
concept HostCacheValue = requires(T v) {
    { v.host } -> std::convertible_to<Self::string_view>;
};

template <HostCacheValue T>
class LRUCache {
  public:
    static constexpr auto max_cache_size = 10000;
    static constexpr auto load_factor = 1.5;

    struct Node {
        T data;
        Node *prev = nullptr;
        Node *next = nullptr;

        explicit Node(T &&d) : data(std::move(d)) {}
        explicit Node(const T &d) : data(d) {}
    };

    explicit LRUCache(size_t cache_size = max_cache_size)
        : table([](const Self::string_view &a, const Self::string_view &b) { return a == b; },
                [](const Self::string_view &key) -> uint64_t { return strHash(key); },
                cache_size *load_factor),
          curr_size(0), max_size(cache_size) {}

    ~LRUCache() {
        Node *curr = head;
        while (curr) {
            Node *next = curr->next;
            delete curr;
            curr = next;
        }
    }

    const T *find(const Self::string_view &host) {
        Self::LockGuard guard(mutex);
        auto *entry = table.Find(host);
        if (entry == nullptr) {
            return nullptr;
        }
        moveToFront(entry->value);
        return &entry->value->data;
    }

    void insert(const T &data) {
        T copy = data;
        insert(std::move(copy));
    }

    void insert(T &&data) {
        Self::LockGuard guard(mutex);
        const Self::string_view host_key(data.host.data(), data.host.size());
        auto *entry = table.Find(host_key);
        if (entry) {
            eraseUnlocked(host_key);
        } else if (curr_size >= max_size) {
            evictLRU();
        }

        Node *node = new Node(std::move(data));
        pushFront(node);
        table[host_key] = node;
        ++curr_size;
    }

    bool erase(const Self::string_view &host) {
        Self::LockGuard guard(mutex);
        return eraseUnlocked(host);
    }

    bool take(const Self::string_view &host, T &out) {
        Self::LockGuard guard(mutex);
        auto *entry = table.Find(host);
        if (entry == nullptr) {
            return false;
        }

        Node *node = entry->value;
        out = std::move(node->data);
        eraseUnlocked(host);
        return true;
    }

    size_t size() const { return curr_size; }

  private:
    mutable Self::Mutex mutex;
    Self::HashTable<Self::string_view, Node *> table;
    size_t curr_size;
    const size_t max_size;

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

    bool eraseUnlocked(const Self::string_view &host) {
        auto *entry = table.Find(host);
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
        table.erase(host);
        delete node;
        --curr_size;
        return true;
    }

    void evictLRU() {
        if (!tail) {
            return;
        }
        const Self::string_view key(tail->data.host.data(), tail->data.host.size());
        eraseUnlocked(key);
    }
};
