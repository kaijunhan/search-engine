#include "Common.h"
#include "HashTable.h"
#include "StringLib.h"
#include <cassert>
#include <iostream>
#include <string>

using namespace Self;
using std::cerr;

// -----------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------

static bool intEqual(const int a, const int b) { return a == b; }
static uint64_t intHash(const int k) { return static_cast<uint64_t>(k) * 2654435761ULL; }

static bool strEqual(const Self::string &a, const Self::string &b) { return a == b; }

// -----------------------------------------------------------------------
// Basic Tests
// -----------------------------------------------------------------------

void testFindInsert() {
    HashTable<int, int> t(intEqual, intHash, 16);
    auto *tuple = t.Find(42, 100);
    assert(tuple != nullptr);
    assert(tuple->key == 42);
    assert(tuple->value == 100);
    assert(t.GetUniqueKeys() == 1);
    std::cout << "testFindInsert passed\n";
}

void testFindExisting() {
    HashTable<int, int> t(intEqual, intHash, 16);
    t.Find(42, 100);
    auto *tuple = t.Find(42, 999);  // should return existing, not insert new
    assert(tuple->value == 100);    // original value preserved
    assert(t.GetUniqueKeys() == 1); // still only 1 key
    std::cout << "testFindExisting passed\n";
}

void testFindConst() {
    HashTable<int, int> t(intEqual, intHash, 16);
    t.Find(42, 100);
    const auto &ct = t;
    auto *tuple = ct.Find(42);
    assert(tuple != nullptr);
    assert(tuple->value == 100);
    assert(ct.Find(99) == nullptr); // not found
    std::cout << "testFindConst passed\n";
}

void testOperatorBracket() {
    HashTable<int, int> t(intEqual, intHash, 16);
    t[42] = 100;
    assert(t[42] == 100);
    t[42] = 200; // update
    assert(t[42] == 200);
    std::cout << "testOperatorBracket passed\n";
}

void testMultipleKeys() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 100; ++i) {
        t.Find(i, i * 10);
    }
    assert(t.GetUniqueKeys() == 100);
    for (int i = 0; i < 100; ++i) {
        auto *tuple = t.Find(i);
        assert(tuple != nullptr);
        assert(tuple->value == i * 10);
    }
    std::cout << "testMultipleKeys passed\n";
}

void testCollisions() {
    // use 1 bucket to force all entries into same chain
    HashTable<int, int> t(intEqual, intHash, 1);
    for (int i = 0; i < 20; ++i) {
        t.Find(i, i * 10);
    }
    assert(t.GetUniqueKeys() == 20);
    for (int i = 0; i < 20; ++i) {
        auto *tuple = t.Find(i);
        assert(tuple != nullptr);
        assert(tuple->value == i * 10);
    }
    std::cout << "testCollisions passed\n";
}

// -----------------------------------------------------------------------
// String Key Tests
// -----------------------------------------------------------------------

void testStringKeys() {
    HashTable<Self::string, int> t(strEqual, strHash, 16);
    t.Find(Self::string("hello"), 1);
    t.Find(Self::string("world"), 2);
    t.Find(Self::string("foo"), 3);

    assert(t.GetUniqueKeys() == 3);
    assert(t.Find(Self::string("hello"))->value == 1);
    assert(t.Find(Self::string("world"))->value == 2);
    assert(t.Find(Self::string("foo"))->value == 3);
    assert(t.Find(Self::string("bar")) == nullptr);
    std::cout << "testStringKeys passed\n";
}

void testStringUpdate() {
    HashTable<Self::string, Self::string> t(strEqual, strHash, 16);
    t.Find(Self::string("key"), Self::string("value1"));
    t[Self::string("key")] = Self::string("value2");
    assert(t[Self::string("key")] == "value2");
    assert(t.GetUniqueKeys() == 1);
    std::cout << "testStringUpdate passed\n";
}

// -----------------------------------------------------------------------
// Clear Tests
// -----------------------------------------------------------------------

void testClear() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 50; ++i)
        t.Find(i, i);
    assert(t.GetUniqueKeys() == 50);

    t.clear();
    assert(t.GetUniqueKeys() == 0);

    // all keys should be gone
    for (int i = 0; i < 50; ++i) {
        assert(t.Find(i) == nullptr);
    }
    std::cout << "testClear passed\n";
}

void testClearThenInsert() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 50; ++i)
        t.Find(i, i);
    t.clear();

    // should be usable after clear
    for (int i = 0; i < 50; ++i)
        t.Find(i, i * 2);
    assert(t.GetUniqueKeys() == 50);
    for (int i = 0; i < 50; ++i) {
        assert(t.Find(i)->value == i * 2);
    }
    std::cout << "testClearThenInsert passed\n";
}

void testClearMultipleTimes() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int round = 0; round < 5; ++round) {
        for (int i = 0; i < 20; ++i)
            t.Find(i, i);
        assert(t.GetUniqueKeys() == 20);
        t.clear();
        assert(t.GetUniqueKeys() == 0);
        for (int i = 0; i < 20; ++i)
            assert(t.Find(i) == nullptr);
    }
    std::cout << "testClearMultipleTimes passed\n";
}

// -----------------------------------------------------------------------
// Optimize Tests
// -----------------------------------------------------------------------

void testOptimize() {
    HashTable<int, int> t(intEqual, intHash, 4);
    for (int i = 0; i < 100; ++i)
        t.Find(i, i);
    t.Optimize();

    // all keys should still be accessible after rehash
    assert(t.GetUniqueKeys() == 100);
    for (int i = 0; i < 100; ++i) {
        auto *tuple = t.Find(i);
        assert(tuple != nullptr);
        assert(tuple->value == i);
    }
    std::cout << "testOptimize passed\n";
}

void testOptimizeEmpty() {
    HashTable<int, int> t(intEqual, intHash, 4);
    t.Optimize(); // should not crash on empty table
    assert(t.GetUniqueKeys() == 0);
    std::cout << "testOptimizeEmpty passed\n";
}

void testOptimizeThenInsert() {
    HashTable<int, int> t(intEqual, intHash, 4);
    for (int i = 0; i < 50; ++i)
        t.Find(i, i);
    t.Optimize();
    // insert more after optimize
    for (int i = 50; i < 100; ++i)
        t.Find(i, i);
    assert(t.GetUniqueKeys() == 100);
    for (int i = 0; i < 100; ++i) {
        assert(t.Find(i)->value == i);
    }
    std::cout << "testOptimizeThenInsert passed\n";
}

// -----------------------------------------------------------------------
// Iterator Tests
// -----------------------------------------------------------------------

void testIterator() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);

    cerr << "unique keys: " << t.GetUniqueKeys() << "\n";
    int count = 0;
    for (auto it = t.begin(); it != t.end(); ++it) {
        cerr << "  key=" << (*it).key << " value=" << (*it).value << "\n";
        assert((*it).value == (*it).key * 10);
        ++count;
        if (count > 20) {
            cerr << "infinite loop!\n";
            break;
        }
    }
    cerr << "count=" << count << "\n";
    assert(count == 10);
    std::cout << "testIterator passed\n";
}

void testIteratorEmpty() {
    HashTable<int, int> t(intEqual, intHash, 16);
    int count = 0;
    for (auto it = t.begin(); it != t.end(); ++it)
        ++count;
    assert(count == 0);
    std::cout << "testIteratorEmpty passed\n";
}

void testIteratorAfterClear() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    t.clear();
    int count = 0;
    for (auto it = t.begin(); it != t.end(); ++it)
        ++count;
    assert(count == 0);
    std::cout << "testIteratorAfterClear passed\n";
}

void testRangeBasedFor() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);
    int count = 0;
    for (const auto &tuple : t) {
        assert(tuple.value == tuple.key * 10);
        ++count;
    }
    assert(count == 10);
    std::cout << "testRangeBasedFor passed\n";
}

// -----------------------------------------------------------------------
// Move-only value type
// -----------------------------------------------------------------------

struct MoveOnly {
    int value;
    MoveOnly() : value(0) {}
    explicit MoveOnly(int v) : value(v) {}
    MoveOnly(const MoveOnly &) = delete;
    MoveOnly &operator=(const MoveOnly &) = delete;
    MoveOnly(MoveOnly &&o) noexcept : value(o.value) { o.value = -1; }
    MoveOnly &operator=(MoveOnly &&o) noexcept {
        value = o.value;
        o.value = -1;
        return *this;
    }
};

void testMoveOnlyValue() {
    HashTable<int, MoveOnly> t(intEqual, intHash, 16);
    t.Find(1, MoveOnly(42));
    t.Find(2, MoveOnly(99));
    assert(t.Find(1)->value.value == 42);
    assert(t.Find(2)->value.value == 99);
    std::cout << "testMoveOnlyValue passed\n";
}

// -----------------------------------------------------------------------
// Stress Test
// -----------------------------------------------------------------------

void testLargeInsert() {
    HashTable<int, int> t(intEqual, intHash, 64);
    const int N = 10000;
    for (int i = 0; i < N; ++i)
        t.Find(i, i);
    assert(t.GetUniqueKeys() == N);
    for (int i = 0; i < N; ++i) {
        assert(t.Find(i)->value == i);
    }
    std::cout << "testLargeInsert passed\n";
}

void testLargeStringInsert() {
    HashTable<Self::string, int> t(strEqual, strHash, 64);
    const int N = 1000;
    for (int i = 0; i < N; ++i) {
        t.Find(Self::string(("key" + std::to_string(i)).c_str()), i);
    }
    assert(t.GetUniqueKeys() == N);
    for (int i = 0; i < N; ++i) {
        auto *tuple = t.Find(Self::string(("key" + std::to_string(i)).c_str()));
        assert(tuple != nullptr);
        assert(tuple->value == i);
    }
    std::cout << "testLargeStringInsert passed\n";
}

// -----------------------------------------------------------------------
// Copy/Move Constructor and Assignment Tests
// -----------------------------------------------------------------------

void testCopyConstructor() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);

    HashTable<int, int> copy(t);
    assert(copy.GetUniqueKeys() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(copy.Find(i)->value == i * 10);
    }
    // original unchanged
    assert(t.GetUniqueKeys() == 10);
    std::cout << "testCopyConstructor passed\n";
}

void testCopyAssignment() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);

    HashTable<int, int> other(intEqual, intHash, 8);
    other.Find(99, 999);
    other = t;

    assert(other.GetUniqueKeys() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(other.Find(i)->value == i * 10);
    }
    assert(other.Find(99) == nullptr); // old data gone
    // original unchanged
    assert(t.GetUniqueKeys() == 10);
    std::cout << "testCopyAssignment passed\n";
}

void testSelfCopyAssignment() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);
    t = t; // self assignment — must not corrupt
    assert(t.GetUniqueKeys() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(t.Find(i)->value == i * 10);
    }
    std::cout << "testSelfCopyAssignment passed\n";
}

void testMoveConstructor() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);

    HashTable<int, int> moved(std::move(t));
    assert(moved.GetUniqueKeys() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(moved.Find(i)->value == i * 10);
    }
    // t should be in valid empty state
    assert(t.GetUniqueKeys() == 0);
    std::cout << "testMoveConstructor passed\n";
}

void testMoveAssignment() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);

    HashTable<int, int> other(intEqual, intHash, 8);
    other.Find(99, 999);
    other = std::move(t);

    assert(other.GetUniqueKeys() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(other.Find(i)->value == i * 10);
    }
    assert(other.Find(99) == nullptr); // old data gone
    assert(t.GetUniqueKeys() == 0);    // t left in valid empty state
    std::cout << "testMoveAssignment passed\n";
}

void testSelfMoveAssignment() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);
    t = std::move(t); // self move — must not corrupt
    // after self move state is unspecified but must be valid (no crash/ub)
    std::cout << "testSelfMoveAssignment passed\n";
}

void testMoveAssignmentThenInsert() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);

    HashTable<int, int> other(intEqual, intHash, 8);
    other = std::move(t);

    // should be fully usable after move assignment
    for (int i = 10; i < 20; ++i)
        other.Find(i, i * 10);
    assert(other.GetUniqueKeys() == 20);
    for (int i = 0; i < 20; ++i) {
        assert(other.Find(i)->value == i * 10);
    }
    std::cout << "testMoveAssignmentThenInsert passed\n";
}

void testMoveAssignmentClearOldData() {
    // verify old buckets are freed — use with valgrind to check leaks
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 100; ++i)
        t.Find(i, i);

    HashTable<int, int> other(intEqual, intHash, 16);
    for (int i = 0; i < 100; ++i)
        other.Find(i + 1000, i);

    other = std::move(t);
    assert(other.GetUniqueKeys() == 100);
    for (int i = 0; i < 100; ++i)
        assert(other.Find(i)->value == i);
    for (int i = 0; i < 100; ++i)
        assert(other.Find(i + 1000) == nullptr);
    std::cout << "testMoveAssignmentClearOldData passed\n";
}

void testSizeEmpty() {
    HashTable<int, int> t(intEqual, intHash, 16);
    assert(t.size() == 0);
    std::cout << "testSizeEmpty passed\n";
}

void testSizeAfterInsert() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 10);
    assert(t.size() == 10);
    std::cout << "testSizeAfterInsert passed\n";
}

void testSizeNoDuplicates() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    // insert same keys again — size should not change
    for (int i = 0; i < 10; ++i)
        t.Find(i, i * 99);
    assert(t.size() == 10);
    std::cout << "testSizeNoDuplicates passed\n";
}

void testSizeAfterClear() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    assert(t.size() == 10);
    t.clear();
    assert(t.size() == 0);
    std::cout << "testSizeAfterClear passed\n";
}

void testSizeAfterClearThenInsert() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    t.clear();
    for (int i = 0; i < 5; ++i)
        t.Find(i, i);
    assert(t.size() == 5);
    std::cout << "testSizeAfterClearThenInsert passed\n";
}

void testSizeAfterOptimize() {
    HashTable<int, int> t(intEqual, intHash, 4);
    for (int i = 0; i < 100; ++i)
        t.Find(i, i);
    assert(t.size() == 100);
    t.Optimize();
    assert(t.size() == 100); // size unchanged after optimize
    std::cout << "testSizeAfterOptimize passed\n";
}

void testSizeMatchesGetUniqueKeys() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 50; ++i)
        t.Find(i, i);
    assert(t.size() == t.GetUniqueKeys());
    std::cout << "testSizeMatchesGetUniqueKeys passed\n";
}

void testSizeAfterMoveConstructor() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    HashTable<int, int> moved(std::move(t));
    assert(moved.size() == 10);
    assert(t.size() == 0);
    std::cout << "testSizeAfterMoveConstructor passed\n";
}

void testSizeAfterMoveAssignment() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    HashTable<int, int> other(intEqual, intHash, 8);
    for (int i = 0; i < 5; ++i)
        other.Find(i, i);
    other = std::move(t);
    assert(other.size() == 10); // has t's data
    assert(t.size() == 0);      // t is empty
    std::cout << "testSizeAfterMoveAssignment passed\n";
}

void testSizeAfterCopyConstructor() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    HashTable<int, int> copy(t);
    assert(copy.size() == 10);
    assert(t.size() == 10); // original unchanged
    std::cout << "testSizeAfterCopyConstructor passed\n";
}

void testSizeAfterCopyAssignment() {
    HashTable<int, int> t(intEqual, intHash, 16);
    for (int i = 0; i < 10; ++i)
        t.Find(i, i);
    HashTable<int, int> other(intEqual, intHash, 8);
    for (int i = 0; i < 5; ++i)
        other.Find(i, i);
    other = t;
    assert(other.size() == 10); // has t's data
    assert(t.size() == 10);     // original unchanged
    std::cout << "testSizeAfterCopyAssignment passed\n";
}

int main() {
    testFindInsert();
    testFindExisting();
    testFindConst();
    testOperatorBracket();
    testMultipleKeys();
    testCollisions();

    testStringKeys();
    testStringUpdate();

    testClear();
    testClearThenInsert();
    testClearMultipleTimes();

    testOptimize();
    testOptimizeEmpty();
    testOptimizeThenInsert();

    testIterator();
    testIteratorEmpty();
    testIteratorAfterClear();
    testRangeBasedFor();

    testMoveOnlyValue();

    testLargeInsert();
    testLargeStringInsert();

    testCopyConstructor();
    testCopyAssignment();
    testSelfCopyAssignment();
    testMoveConstructor();
    testMoveAssignment();
    testSelfMoveAssignment();
    testMoveAssignmentThenInsert();
    testMoveAssignmentClearOldData();

    testSizeEmpty();
    testSizeAfterInsert();
    testSizeNoDuplicates();
    testSizeAfterClear();
    testSizeAfterClearThenInsert();
    testSizeAfterOptimize();
    testSizeMatchesGetUniqueKeys();
    testSizeAfterMoveConstructor();
    testSizeAfterMoveAssignment();
    testSizeAfterCopyConstructor();
    testSizeAfterCopyAssignment();

    std::cout << "\nAll HashTable tests passed!\n\n";
    return 0;
}