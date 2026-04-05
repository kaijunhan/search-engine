#include "../linked_list/linked_list.h"
#include "HashTable.h"
#include <cstdint>

template <typename K, typename V>
class LRUCache {
  private:
    struct Tuple {
        K key;
        V value;
    }; // or a class instead that has a ctor using move, like hashtable
    uint64_t capacity;
    List<Tuple> cacheList;
    Self::HashTable<K, Node<Tuple> *> cacheMap;

  public:
    LRUCache(uint64_t capacity_in, bool (*compareEqual)(const K &, const K &),
             uint64_t (*hash)(const K &))
        : capacity(capacity_in), cacheMap(compareEqual, hash, capacity_in * 2) {
        //  TODO: how to init cacheMap HashTable
    }

    bool get(const K &key, V &val) {
        auto *entry = cacheMap.Find(key);
        if (!entry) {
            return false;
        }

        Node<Tuple> *node = entry->value;
        cacheList.move_to_front(node);

        val = node->data.value;
        return true;
    }

    void put(const K &key, V &val) {
        auto *entry = cacheMap.Find(key);
        if (entry) {
            Node<Tuple> *node = entry->value;
            node->data.value = std::move(val);
            cacheList.move_to_front(node);
        } else {
            if (cacheMap.size() >= capacity) {
                K keyRemove = cacheList.tail->data.key;
                cacheMap.Remove(keyRemove); // TODO: implement a remove in hash table?
                cacheList.pop_back();
            }
            Node<Tuple> *newNode = cacheList.push_front({key, std::move(val)});
            cacheMap.Find(key, newNode);
        }
    }
};