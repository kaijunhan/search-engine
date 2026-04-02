#pragma once

#include "Common.h"
#include "HashTable.h"
#include "StringLib.h"
#include "lock.h"

struct DNSCache {
    Self::Mutex mutex;

    static constexpr auto max_cache_size = 10000;
    static constexpr auto load_factor = 1.5;

    struct Node {
        Self::string host;
        uint32_t ip;
        Node *prev = nullptr;
        Node *next = nullptr;
        Node(const Self::string &h, uint32_t ip) : host(h), ip(ip) {}
    };

    Self::HashTable<Self::string_view, Node *> table;
    size_t curr_size;
    const size_t max_size;

    Node *head = nullptr;
    Node *tail = nullptr;

    DNSCache(uint32_t cache_size = max_cache_size)
        : table([](const Self::string_view &a, const Self::string_view &b) { return a == b; },
                [](const Self::string_view &key) -> uint64_t { return strHash(key); },
                cache_size *load_factor),
          curr_size(0), max_size(cache_size) {}

    ~DNSCache() {
        Node *curr = head;
        while (curr) {
            Node *next = curr->next;
            delete curr;
            curr = next;
        }
    }

    // returns 0 if not found
    uint32_t find(const Self::string_view &host) {
        Self::LockGuard guard(mutex);
        auto *entry = table.Find(host);
        if (entry == nullptr) {
            return 0;
        }
        moveToFront(entry->value);
        return entry->value->ip;
    }

    void insert(const Self::string &host, uint32_t ip) {
        Self::LockGuard guard(mutex);
        auto *entry = table.Find(host);
        if (entry) {
            entry->value->ip = ip;
            moveToFront(entry->value);
            return;
        }
        if (curr_size >= max_size) {
            evictLRU();
        }
        Node *node = new Node(host, ip);
        pushFront(node);
        table[Self::string_view(node->host.data(), node->host.size())] = node;
        ++curr_size;
    }

  private:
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
        if (node == head)
            return;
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
        if (!tail)
            return;
        Node *victim = tail;
        if (victim->prev) {
            victim->prev->next = nullptr;
        } else {
            head = nullptr;
        }
        tail = victim->prev;
        table.erase(Self::string_view(victim->host.data(), victim->host.size()));
        delete victim;
        --curr_size;
    }
};