#include "circular_buffer.h"
#include <cassert>
#include <iostream>
#include <string>

// -----------------------------------------------------------------------
// Non-trivial test classes
// -----------------------------------------------------------------------

struct LifetimeTracker {
    static int alive;
    int id;
    LifetimeTracker() : id(0) { ++alive; }
    explicit LifetimeTracker(int id) : id(id) { ++alive; }
    LifetimeTracker(const LifetimeTracker &o) : id(o.id) { ++alive; }
    LifetimeTracker(LifetimeTracker &&o) noexcept : id(o.id) {
        ++alive;
        o.id = -1;
    }
    ~LifetimeTracker() { --alive; }
    LifetimeTracker &operator=(const LifetimeTracker &o) {
        id = o.id;
        return *this;
    }
    LifetimeTracker &operator=(LifetimeTracker &&o) noexcept {
        id = o.id;
        o.id = -1;
        return *this;
    }
};
int LifetimeTracker::alive = 0;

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

// -----------------------------------------------------------------------
// Basic Tests
// -----------------------------------------------------------------------

void testDefaultConstructor() {
    CircularBuffer<int> buf;
    assert(buf.size() == 0);
    std::cout << "testDefaultConstructor passed\n";
}

void testCustomCapacityConstructor() {
    CircularBuffer<int> buf(64);
    assert(buf.size() == 0);
    std::cout << "testCustomCapacityConstructor passed\n";
}

void testEmplaceBackAndSize() {
    CircularBuffer<int> buf;
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.emplace_back(3);
    assert(buf.size() == 3);
    assert(buf[0] == 1);
    assert(buf[1] == 2);
    assert(buf[2] == 3);
    std::cout << "testEmplaceBackAndSize passed\n";
}

void testPopFront() {
    CircularBuffer<int> buf;
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.emplace_back(3);
    buf.pop_front();
    assert(buf.size() == 2);
    assert(buf[0] == 2);
    assert(buf[1] == 3);
    std::cout << "testPopFront passed\n";
}

void testPopFrontEmpty() {
    CircularBuffer<int> buf;
    bool threw = false;
    try {
        buf.pop_front();
    } catch (const std::runtime_error &) {
        threw = true;
    }
    assert(threw);
    std::cout << "testPopFrontEmpty passed\n";
}

void testFIFOOrder() {
    CircularBuffer<int> buf;
    for (int i = 0; i < 10; ++i)
        buf.emplace_back(i);
    for (int i = 0; i < 10; ++i) {
        assert(buf[0] == i);
        buf.pop_front();
    }
    assert(buf.size() == 0);
    std::cout << "testFIFOOrder passed\n";
}

void testWraparound() {
    CircularBuffer<int> buf(4);
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.pop_front();
    buf.pop_front();
    buf.emplace_back(3);
    buf.emplace_back(4);
    buf.emplace_back(5);
    assert(buf.size() == 3);
    assert(buf[0] == 3);
    assert(buf[1] == 4);
    assert(buf[2] == 5);
    std::cout << "testWraparound passed\n";
}

// -----------------------------------------------------------------------
// Resize Tests
// -----------------------------------------------------------------------

void testResizeGrow() {
    CircularBuffer<int> buf;
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.resize(5);
    assert(buf.size() == 5);
    assert(buf[0] == 1);
    assert(buf[1] == 2);
    assert(buf[2] == 0);
    assert(buf[3] == 0);
    assert(buf[4] == 0);
    std::cout << "testResizeGrow passed\n";
}

void testResizeShrink() {
    CircularBuffer<int> buf;
    for (int i = 0; i < 5; ++i)
        buf.emplace_back(i);
    buf.resize(3);
    assert(buf.size() == 3);
    assert(buf[0] == 0);
    assert(buf[1] == 1);
    assert(buf[2] == 2);
    std::cout << "testResizeShrink passed\n";
}

void testResizeSame() {
    CircularBuffer<int> buf;
    buf.emplace_back(42);
    buf.resize(1);
    assert(buf.size() == 1);
    assert(buf[0] == 42);
    std::cout << "testResizeSame passed\n";
}

void testResizeToZero() {
    CircularBuffer<int> buf;
    for (int i = 0; i < 5; ++i)
        buf.emplace_back(i);
    buf.resize(0);
    assert(buf.size() == 0);
    std::cout << "testResizeToZero passed\n";
}

void testResizeShrinkDestroys() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 5; ++i)
            buf.emplace_back(i);
        assert(LifetimeTracker::alive == 5);
        buf.resize(2);
        assert(LifetimeTracker::alive == 2); // 3 destroyed
        assert(buf.size() == 2);
        assert(buf[0].id == 0);
        assert(buf[1].id == 1);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testResizeShrinkDestroys passed\n";
}

void testResizeGrowConstructs() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        buf.emplace_back(1);
        assert(LifetimeTracker::alive == 1);
        buf.resize(4);
        assert(LifetimeTracker::alive == 4); // 3 new default constructed
        assert(buf.size() == 4);
        assert(buf[0].id == 1);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testResizeGrowConstructs passed\n";
}

void testResizeAfterWraparound() {
    CircularBuffer<int> buf(4);
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.pop_front();
    buf.pop_front();
    // front is now at index 2, not 0
    buf.emplace_back(10);
    buf.emplace_back(20);
    buf.resize(4); // grow while wrapped
    assert(buf.size() == 4);
    assert(buf[0] == 10);
    assert(buf[1] == 20);
    assert(buf[2] == 0);
    assert(buf[3] == 0);
    std::cout << "testResizeAfterWraparound passed\n";
}

// -----------------------------------------------------------------------
// Growth / Reallocation Tests
// -----------------------------------------------------------------------

void testGrowthPreservesOrder() {
    CircularBuffer<int> buf(4);
    for (int i = 0; i < 100; ++i)
        buf.emplace_back(i);
    assert(buf.size() == 100);
    for (int i = 0; i < 100; ++i)
        assert(buf[i] == i);
    std::cout << "testGrowthPreservesOrder passed\n";
}

void testGrowthAfterWraparound() {
    CircularBuffer<int> buf(4);
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.pop_front();
    buf.pop_front();
    for (int i = 0; i < 10; ++i)
        buf.emplace_back(i);
    assert(buf.size() == 10);
    for (int i = 0; i < 10; ++i)
        assert(buf[i] == i);
    std::cout << "testGrowthAfterWraparound passed\n";
}

// -----------------------------------------------------------------------
// String Tests
// -----------------------------------------------------------------------

void testWithStrings() {
    CircularBuffer<std::string> buf;
    buf.emplace_back("hello");
    buf.emplace_back("world");
    assert(buf.size() == 2);
    assert(buf[0] == "hello");
    assert(buf[1] == "world");
    buf.pop_front();
    assert(buf[0] == "world");
    std::cout << "testWithStrings passed\n";
}

void testEmplaceBackStringConstruct() {
    CircularBuffer<std::string> buf;
    buf.emplace_back(5, 'a'); // constructs "aaaaa" in place
    assert(buf[0] == "aaaaa");
    std::cout << "testEmplaceBackStringConstruct passed\n";
}

void testStringGrowth() {
    CircularBuffer<std::string> buf(4);
    for (int i = 0; i < 100; ++i)
        buf.emplace_back(std::to_string(i));
    for (int i = 0; i < 100; ++i)
        assert(buf[i] == std::to_string(i));
    std::cout << "testStringGrowth passed\n";
}

void testStringResizeShrinkDestroys() {
    // std::string has heap allocation — resize shrink must call destructors
    CircularBuffer<std::string> buf;
    buf.emplace_back("a long string that definitely heap allocates");
    buf.emplace_back("another long string that definitely heap allocates");
    buf.emplace_back("yet another one");
    buf.resize(1);
    assert(buf.size() == 1);
    assert(buf[0] == "a long string that definitely heap allocates");
    std::cout << "testStringResizeShrinkDestroys passed\n";
}

// -----------------------------------------------------------------------
// Lifetime Tests
// -----------------------------------------------------------------------

void testLifetimeOnEmplaceBack() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 10; ++i) {
            buf.emplace_back(i);
            assert(LifetimeTracker::alive == (int)buf.size());
        }
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnEmplaceBack passed\n";
}

void testLifetimeOnPopFront() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 5; ++i)
            buf.emplace_back(i);
        assert(LifetimeTracker::alive == 5);
        buf.pop_front();
        assert(LifetimeTracker::alive == 4);
        buf.pop_front();
        assert(LifetimeTracker::alive == 3);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnPopFront passed\n";
}

void testLifetimeOnGrowth() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf(4);
        for (int i = 0; i < 100; ++i) {
            buf.emplace_back(i);
            assert(LifetimeTracker::alive == (int)buf.size());
        }
        for (int i = 0; i < 100; ++i)
            assert(buf[i].id == i);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnGrowth passed\n";
}

void testLifetimeOnWraparoundGrowth() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf(4);
        buf.emplace_back(0);
        buf.emplace_back(1);
        buf.pop_front();
        buf.pop_front();
        assert(LifetimeTracker::alive == 0);
        for (int i = 0; i < 10; ++i)
            buf.emplace_back(i);
        assert(LifetimeTracker::alive == 10);
        for (int i = 0; i < 10; ++i)
            assert(buf[i].id == i);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnWraparoundGrowth passed\n";
}

void testLifetimeOnResizeShrink() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 10; ++i)
            buf.emplace_back(i);
        assert(LifetimeTracker::alive == 10);
        buf.resize(3);
        assert(LifetimeTracker::alive == 3); // 7 destroyed
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnResizeShrink passed\n";
}

void testLifetimeOnResizeGrow() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 3; ++i)
            buf.emplace_back(i);
        assert(LifetimeTracker::alive == 3);
        buf.resize(8);
        assert(LifetimeTracker::alive == 8); // 5 new default constructed
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnResizeGrow passed\n";
}

// -----------------------------------------------------------------------
// Move-Only Type Tests
// -----------------------------------------------------------------------

void testMoveOnlyEmplaceBack() {
    CircularBuffer<MoveOnly> buf;
    buf.emplace_back(1);
    buf.emplace_back(2);
    buf.emplace_back(3);
    assert(buf[0].value == 1);
    assert(buf[1].value == 2);
    assert(buf[2].value == 3);
    std::cout << "testMoveOnlyEmplaceBack passed\n";
}

void testMoveOnlyPopFront() {
    CircularBuffer<MoveOnly> buf;
    buf.emplace_back(10);
    buf.emplace_back(20);
    buf.pop_front();
    assert(buf.size() == 1);
    assert(buf[0].value == 20);
    std::cout << "testMoveOnlyPopFront passed\n";
}

void testMoveOnlyGrowth() {
    CircularBuffer<MoveOnly> buf(4);
    for (int i = 0; i < 100; ++i)
        buf.emplace_back(i);
    assert(buf.size() == 100);
    for (int i = 0; i < 100; ++i)
        assert(buf[i].value == i);
    std::cout << "testMoveOnlyGrowth passed\n";
}

void testMoveOnlyWraparoundGrowth() {
    CircularBuffer<MoveOnly> buf(4);
    buf.emplace_back(0);
    buf.emplace_back(1);
    buf.pop_front();
    buf.pop_front();
    for (int i = 0; i < 10; ++i)
        buf.emplace_back(i);
    assert(buf.size() == 10);
    for (int i = 0; i < 10; ++i)
        assert(buf[i].value == i);
    std::cout << "testMoveOnlyWraparoundGrowth passed\n";
}

// -----------------------------------------------------------------------
// Interleaved Push/Pop Tests
// -----------------------------------------------------------------------

void testInterleavedPushPop() {
    CircularBuffer<int> buf(4);
    for (int round = 0; round < 10; ++round) {
        for (int i = 0; i < 3; ++i)
            buf.emplace_back(round * 3 + i);
        for (int i = 0; i < 3; ++i) {
            assert(buf[0] == round * 3 + i);
            buf.pop_front();
        }
    }
    assert(buf.size() == 0);
    std::cout << "testInterleavedPushPop passed\n";
}

void testInterleavedLifetime() {
    LifetimeTracker::alive = 0;
    CircularBuffer<LifetimeTracker> buf;
    for (int i = 0; i < 100; ++i) {
        buf.emplace_back(i);
        if (i % 3 == 0)
            buf.pop_front();
        assert(LifetimeTracker::alive == (int)buf.size());
    }
    std::cout << "testInterleavedLifetime passed\n";
}

int main() {
    testDefaultConstructor();
    testCustomCapacityConstructor();
    testEmplaceBackAndSize();
    testPopFront();
    testPopFrontEmpty();
    testFIFOOrder();
    testWraparound();

    testResizeGrow();
    testResizeShrink();
    testResizeSame();
    testResizeToZero();
    testResizeShrinkDestroys();
    testResizeGrowConstructs();
    testResizeAfterWraparound();

    testGrowthPreservesOrder();
    testGrowthAfterWraparound();

    testWithStrings();
    testEmplaceBackStringConstruct();
    testStringGrowth();
    testStringResizeShrinkDestroys();

    testLifetimeOnEmplaceBack();
    testLifetimeOnPopFront();
    testLifetimeOnGrowth();
    testLifetimeOnWraparoundGrowth();
    testLifetimeOnResizeShrink();
    testLifetimeOnResizeGrow();

    testMoveOnlyEmplaceBack();
    testMoveOnlyPopFront();
    testMoveOnlyGrowth();
    testMoveOnlyWraparoundGrowth();

    testInterleavedPushPop();
    testInterleavedLifetime();

    std::cout << "\nAll CircularBuffer tests passed!\n";
    return 0;
}