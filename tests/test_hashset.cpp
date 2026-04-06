#include "hashset.h"
#include <cassert>
#include <iostream>
#include <string>

// helpers
auto strEqual = [](const std::string &a, const std::string &b) { return a == b; };
auto strHash = [](const std::string &k) -> uint64_t {
    uint64_t h = 14695981039346656037ULL;
    for (char c : k) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
};
auto intEqual = [](const int &a, const int &b) { return a == b; };
auto intHash = [](const int &k) -> uint64_t { return static_cast<uint64_t>(k) * 2654435761ULL; };

void test_basic_insert_contains() {
    Self::HashSet<std::string> s(strEqual, strHash, 16);
    assert(s.size() == 0);
    assert(s.insert("hello") == true);
    assert(s.insert("world") == true);
    assert(s.insert("hello") == false); // duplicate
    assert(s.size() == 2);
    assert(s.contains("hello") == true);
    assert(s.contains("world") == true);
    assert(s.contains("foo") == false);
    std::cout << "test_basic_insert_contains PASSED\n";
}

void test_erase() {
    Self::HashSet<std::string> s(strEqual, strHash, 16);
    s.insert("a");
    s.insert("b");
    s.insert("c");
    assert(s.erase("b") == true);
    assert(s.contains("b") == false);
    assert(s.size() == 2);
    assert(s.erase("b") == false); // already erased
    assert(s.erase("z") == false); // never existed
    std::cout << "test_erase PASSED\n";
}

void test_clear() {
    Self::HashSet<std::string> s(strEqual, strHash, 16);
    s.insert("x");
    s.insert("y");
    s.clear();
    assert(s.size() == 0);
    assert(s.contains("x") == false);
    // can still insert after clear
    assert(s.insert("x") == true);
    assert(s.size() == 1);
    std::cout << "test_clear PASSED\n";
}

void test_copy_constructor() {
    Self::HashSet<std::string> s1(strEqual, strHash, 16);
    s1.insert("a");
    s1.insert("b");
    s1.insert("c");

    Self::HashSet<std::string> s2(s1); // copy
    assert(s2.size() == 3);
    assert(s2.contains("a") == true);
    assert(s2.contains("b") == true);
    assert(s2.contains("c") == true);

    // modifying s2 does not affect s1
    s2.erase("a");
    assert(s2.contains("a") == false);
    assert(s1.contains("a") == true); // s1 unchanged
    assert(s1.size() == 3);
    std::cout << "test_copy_constructor PASSED\n";
}

void test_copy_assignment() {
    Self::HashSet<std::string> s1(strEqual, strHash, 16);
    s1.insert("x");
    s1.insert("y");

    Self::HashSet<std::string> s2(strEqual, strHash, 4);
    s2.insert("z");
    s2 = s1; // copy assign

    assert(s2.size() == 2);
    assert(s2.contains("x") == true);
    assert(s2.contains("y") == true);
    assert(s2.contains("z") == false);

    // modifying s1 does not affect s2
    s1.insert("w");
    assert(s2.contains("w") == false);

    // self assignment
    s2 = s2;
    assert(s2.size() == 2);
    std::cout << "test_copy_assignment PASSED\n";
}

void test_move_constructor() {
    Self::HashSet<std::string> s1(strEqual, strHash, 16);
    s1.insert("a");
    s1.insert("b");
    s1.insert("c");

    Self::HashSet<std::string> s2(std::move(s1)); // move

    assert(s2.size() == 3);
    assert(s2.contains("a") == true);
    assert(s2.contains("b") == true);
    assert(s2.contains("c") == true);

    // s1 should be in valid empty state
    assert(s1.size() == 0);
    assert(s1.buckets == nullptr);

    // s2 is fully functional after move
    s2.insert("d");
    assert(s2.contains("d") == true);
    assert(s2.size() == 4);
    std::cout << "test_move_constructor PASSED\n";
}

void test_move_assignment() {
    Self::HashSet<std::string> s1(strEqual, strHash, 16);
    s1.insert("p");
    s1.insert("q");

    Self::HashSet<std::string> s2(strEqual, strHash, 4);
    s2.insert("z");

    s2 = std::move(s1); // move assign

    assert(s2.size() == 2);
    assert(s2.contains("p") == true);
    assert(s2.contains("q") == true);
    assert(s2.contains("z") == false);

    // s1 in valid empty state
    assert(s1.size() == 0);
    assert(s1.buckets == nullptr);

    // self move assignment
    s2 = std::move(s2);
    assert(s2.size() == 2);
    std::cout << "test_move_assignment PASSED\n";
}

void test_move_key_insert() {
    Self::HashSet<std::string> s(strEqual, strHash, 16);
    std::string key = "moveme";
    s.insert(std::move(key));
    assert(s.contains("moveme") == true);
    assert(key.empty()); // moved from
    std::cout << "test_move_key_insert PASSED\n";
}

void test_iterator() {
    Self::HashSet<int> s(intEqual, intHash, 16);
    s.insert(1);
    s.insert(2);
    s.insert(3);
    s.insert(4);
    s.insert(5);

    int count = 0;
    int sum = 0;
    for (auto it = s.begin(); it != s.end(); ++it) {
        sum += *it;
        ++count;
    }
    assert(count == 5);
    assert(sum == 15);
    std::cout << "test_iterator PASSED\n";
}

void test_iterator_empty() {
    Self::HashSet<int> s(intEqual, intHash, 16);
    int count = 0;
    for (auto it = s.begin(); it != s.end(); ++it) {
        ++count;
    }
    assert(count == 0);
    std::cout << "test_iterator_empty PASSED\n";
}

void test_optimize() {
    Self::HashSet<int> s(intEqual, intHash, 2); // small bucket count
    for (int i = 0; i < 100; ++i) {
        s.insert(i);
    }
    assert(s.size() == 100);
    s.Optimize(1.5);
    // all elements still accessible after optimize
    for (int i = 0; i < 100; ++i) {
        assert(s.contains(i));
    }
    assert(s.size() == 100);
    std::cout << "test_optimize PASSED\n";
}

void test_collision_handling() {
    // use bucket count of 1 to force all collisions
    Self::HashSet<int> s(intEqual, intHash, 1);
    s.insert(1);
    s.insert(2);
    s.insert(3);
    assert(s.size() == 3);
    assert(s.contains(1));
    assert(s.contains(2));
    assert(s.contains(3));
    assert(s.erase(2));
    assert(!s.contains(2));
    assert(s.contains(1));
    assert(s.contains(3));
    std::cout << "test_collision_handling PASSED\n";
}

void test_insert_move_key() {
    // test that insert(Key&&) actually moves
    struct MoveOnly {
        int val;
        bool moved = false;
        MoveOnly(int v) : val(v) {}
        MoveOnly(MoveOnly &&o) noexcept : val(o.val) { o.moved = true; }
        MoveOnly(const MoveOnly &) = delete;
        MoveOnly &operator=(const MoveOnly &) = delete;
    };
    auto eq = [](const MoveOnly &a, const MoveOnly &b) { return a.val == b.val; };
    auto h = [](const MoveOnly &k) -> uint64_t { return k.val; };
    Self::HashSet<MoveOnly> s(eq, h, 16);
    MoveOnly m(42);
    s.insert(std::move(m));
    assert(m.moved == true);
    std::cout << "test_insert_move_key PASSED\n";
}

void test_move_invalidates_old_set() {
    Self::HashSet<std::string> s1(strEqual, strHash, 16);
    s1.insert("a");
    s1.insert("b");

    void *old_buckets = static_cast<void *>(s1.buckets);
    Self::HashSet<std::string> s2(std::move(s1));

    // s2 owns the old buckets — same pointer
    assert(static_cast<void *>(s2.buckets) == old_buckets);
    // s1 has no buckets
    assert(s1.buckets == nullptr);
    assert(s1.numberOfBuckets == 0);
    assert(s1.uniqueKeys == 0);
    std::cout << "test_move_invalidates_old_set PASSED\n";
}

void test_resource_not_duplicated_on_move() {
    // track destructor calls to ensure no double-free
    static int destructor_count = 0;
    static int constructor_count = 0;

    struct Tracked {
        int id;
        Tracked(int i) : id(i) { ++constructor_count; }
        Tracked(const Tracked &o) : id(o.id) { ++constructor_count; }
        Tracked(Tracked &&o) noexcept : id(o.id) {
            o.id = -1;
            ++constructor_count;
        }
        ~Tracked() { ++destructor_count; }
        bool operator==(const Tracked &o) const { return id == o.id; }
    };

    auto eq = [](const Tracked &a, const Tracked &b) { return a == b; };
    auto h = [](const Tracked &k) -> uint64_t { return k.id; };

    constructor_count = destructor_count = 0;
    {
        Self::HashSet<Tracked> s1(eq, h, 16);
        s1.insert(Tracked(1));
        s1.insert(Tracked(2));
        s1.insert(Tracked(3));
        int constructs_before_move = constructor_count;

        Self::HashSet<Tracked> s2(std::move(s1));
        // move should not construct new Tracked objects
        assert(constructor_count == constructs_before_move);
        // s2 owns all 3
        assert(s2.size() == 3);
    } // s2 destructs here — should destroy exactly 3 Tracked objects (the ones in nodes)

    // every constructed object should be destructed
    assert(destructor_count == constructor_count);
    std::cout << "test_resource_not_duplicated_on_move PASSED\n";
}

void test_fd_like_resource() {
    // simulate a file-descriptor-like resource that must not be duplicated
    struct FdResource {
        int fd;
        bool *closed;

        FdResource(int f, bool *c) : fd(f), closed(c) {}
        FdResource(const FdResource &) = delete; // not copyable
        FdResource(FdResource &&o) noexcept : fd(o.fd), closed(o.closed) {
            o.fd = -1;
            o.closed = nullptr;
        }
        ~FdResource() {
            if (fd != -1 && closed) {
                *closed = true; // simulate close()
            }
        }
        bool operator==(const FdResource &o) const { return fd == o.fd; }
    };

    auto eq = [](const FdResource &a, const FdResource &b) { return a == b; };
    auto h = [](const FdResource &k) -> uint64_t { return k.fd; };

    bool closed1 = false, closed2 = false;
    {
        Self::HashSet<FdResource> s1(eq, h, 16);
        s1.insert(FdResource(10, &closed1));
        s1.insert(FdResource(20, &closed2));

        assert(!closed1 && !closed2); // not closed yet

        Self::HashSet<FdResource> s2(std::move(s1));

        // move should not close the fds
        assert(!closed1 && !closed2);
        assert(s1.size() == 0);
        assert(s2.size() == 2);
    } // s2 destructs — fds should be closed exactly once

    assert(closed1 && closed2);
    std::cout << "test_fd_like_resource PASSED\n";
}

void test_erase_destructs_properly() {
    static int destructor_count = 0;
    struct Counted {
        int id;
        bool is_node; // true = actually stored in set
        Counted(int i, bool node = false) : id(i), is_node(node) {}
        Counted(Counted &&o) noexcept : id(o.id), is_node(o.is_node) { o.id = -1; }
        Counted(const Counted &o) : id(o.id), is_node(o.is_node) {}
        ~Counted() {
            if (id != -1 && is_node)
                ++destructor_count;
        }
    };

    auto eq = [](const Counted &a, const Counted &b) { return a.id == b.id; };
    auto h = [](const Counted &k) -> uint64_t { return k.id; };

    destructor_count = 0;
    {
        Self::HashSet<Counted> s(eq, h, 16);
        s.insert(Counted(1, true));
        s.insert(Counted(2, true));
        s.insert(Counted(3, true));
        s.erase(Counted(2)); // erases node with id=2, is_node=true
        assert(destructor_count == 1);
        assert(s.size() == 2);
    }
    assert(destructor_count == 3);
    std::cout << "test_erase_destructs_properly PASSED\n";
}

void test_move_assign_destructs_old_elements() {
    static int destructor_count = 0;
    struct Counted {
        int id;
        Counted(int i) : id(i) {}
        Counted(Counted &&o) noexcept : id(o.id) { o.id = -1; }
        Counted(const Counted &o) : id(o.id) {}
        ~Counted() {
            if (id != -1)
                ++destructor_count;
        }
    };

    auto eq = [](const Counted &a, const Counted &b) { return a.id == b.id; };
    auto h = [](const Counted &k) -> uint64_t { return k.id; };

    destructor_count = 0;
    {
        Self::HashSet<Counted> s1(eq, h, 16);
        s1.insert(Counted(1));
        s1.insert(Counted(2));

        Self::HashSet<Counted> s2(eq, h, 16);
        s2.insert(Counted(10));
        s2.insert(Counted(20));
        s2.insert(Counted(30));

        int before = destructor_count;
        s2 = std::move(s1);                     // s2's old elements (10,20,30) should be destructed
        assert(destructor_count == before + 3); // 3 old elements destroyed
        assert(s2.size() == 2);
        assert(s2.contains(Counted(1)));
        assert(s2.contains(Counted(2)));
    }
    std::cout << "test_move_assign_destructs_old_elements PASSED\n";
}

void test_insert_duplicate_does_not_destruct_existing() {
    static int destructor_count = 0;
    struct Counted {
        int id;
        Counted(int i) : id(i) {}
        Counted(Counted &&o) noexcept : id(o.id) { o.id = -1; }
        Counted(const Counted &o) : id(o.id) {}
        ~Counted() {
            if (id != -1)
                ++destructor_count;
        }
    };

    auto eq = [](const Counted &a, const Counted &b) { return a.id == b.id; };
    auto h = [](const Counted &k) -> uint64_t { return k.id; };

    destructor_count = 0;
    {
        Self::HashSet<Counted> s(eq, h, 16);
        s.insert(Counted(1));
        int before = destructor_count;
        bool inserted = s.insert(Counted(1)); // duplicate — should not replace existing
        assert(!inserted);
        // the attempted duplicate should be destructed (the temp object)
        // but the existing node should NOT be destructed
        assert(destructor_count == before + 1); // only the rejected duplicate
        assert(s.size() == 1);
    }
    std::cout << "test_insert_duplicate_does_not_destruct_existing PASSED\n";
}

int main() {
    test_basic_insert_contains();
    test_erase();
    test_clear();
    test_copy_constructor();
    test_copy_assignment();
    test_move_constructor();
    test_move_assignment();
    test_move_key_insert();
    test_iterator();
    test_iterator_empty();
    test_optimize();
    test_collision_handling();
    test_insert_move_key();
    test_move_invalidates_old_set();
    test_resource_not_duplicated_on_move();
    test_fd_like_resource();
    test_erase_destructs_properly();
    test_move_assign_destructs_old_elements();
    test_insert_duplicate_does_not_destruct_existing();
    std::cout << "\nAll tests PASSED\n";
    return 0;
}