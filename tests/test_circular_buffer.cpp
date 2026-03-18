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
    buf.emplace(1);
    buf.emplace(2);
    buf.emplace(3);
    assert(buf.size() == 3);
    assert(buf[0] == 1);
    assert(buf[1] == 2);
    assert(buf[2] == 3);
    std::cout << "testEmplaceBackAndSize passed\n";
}

void testPopFront() {
    CircularBuffer<int> buf;
    buf.emplace(1);
    buf.emplace(2);
    buf.emplace(3);
    buf.pop();
    assert(buf.size() == 2);
    assert(buf[0] == 2);
    assert(buf[1] == 3);
    std::cout << "testPopFront passed\n";
}

void testPopFrontEmpty() {
    CircularBuffer<int> buf;
    bool threw = false;
    try {
        buf.pop();
    } catch (const std::runtime_error &) {
        threw = true;
    }
    assert(threw);
    std::cout << "testPopFrontEmpty passed\n";
}

void testFIFOOrder() {
    CircularBuffer<int> buf;
    for (int i = 0; i < 10; ++i)
        buf.emplace(i);
    for (int i = 0; i < 10; ++i) {
        assert(buf[0] == i);
        buf.pop();
    }
    assert(buf.size() == 0);
    std::cout << "testFIFOOrder passed\n";
}

void testWraparound() {
    CircularBuffer<int> buf(4);
    buf.emplace(1);
    buf.emplace(2);
    buf.pop();
    buf.pop();
    buf.emplace(3);
    buf.emplace(4);
    buf.emplace(5);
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
    buf.emplace(1);
    buf.emplace(2);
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
        buf.emplace(i);
    buf.resize(3);
    assert(buf.size() == 3);
    assert(buf[0] == 0);
    assert(buf[1] == 1);
    assert(buf[2] == 2);
    std::cout << "testResizeShrink passed\n";
}

void testResizeSame() {
    CircularBuffer<int> buf;
    buf.emplace(42);
    buf.resize(1);
    assert(buf.size() == 1);
    assert(buf[0] == 42);
    std::cout << "testResizeSame passed\n";
}

void testResizeToZero() {
    CircularBuffer<int> buf;
    for (int i = 0; i < 5; ++i)
        buf.emplace(i);
    buf.resize(0);
    assert(buf.size() == 0);
    std::cout << "testResizeToZero passed\n";
}

void testResizeShrinkDestroys() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 5; ++i)
            buf.emplace(i);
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
        buf.emplace(1);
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
    buf.emplace(1);
    buf.emplace(2);
    buf.pop();
    buf.pop();
    // front is now at index 2, not 0
    buf.emplace(10);
    buf.emplace(20);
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
        buf.emplace(i);
    assert(buf.size() == 100);
    for (int i = 0; i < 100; ++i)
        assert(buf[i] == i);
    std::cout << "testGrowthPreservesOrder passed\n";
}

void testGrowthAfterWraparound() {
    CircularBuffer<int> buf(4);
    buf.emplace(1);
    buf.emplace(2);
    buf.pop();
    buf.pop();
    for (int i = 0; i < 10; ++i)
        buf.emplace(i);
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
    buf.emplace("hello");
    buf.emplace("world");
    assert(buf.size() == 2);
    assert(buf[0] == "hello");
    assert(buf[1] == "world");
    buf.pop();
    assert(buf[0] == "world");
    std::cout << "testWithStrings passed\n";
}

void testEmplaceBackStringConstruct() {
    CircularBuffer<std::string> buf;
    buf.emplace(5, 'a'); // constructs "aaaaa" in place
    assert(buf[0] == "aaaaa");
    std::cout << "testEmplaceBackStringConstruct passed\n";
}

void testStringGrowth() {
    CircularBuffer<std::string> buf(4);
    for (int i = 0; i < 100; ++i)
        buf.emplace(std::to_string(i));
    for (int i = 0; i < 100; ++i)
        assert(buf[i] == std::to_string(i));
    std::cout << "testStringGrowth passed\n";
}

void testStringResizeShrinkDestroys() {
    // std::string has heap allocation — resize shrink must call destructors
    CircularBuffer<std::string> buf;
    buf.emplace("a long string that definitely heap allocates");
    buf.emplace("another long string that definitely heap allocates");
    buf.emplace("yet another one");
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
            buf.emplace(i);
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
            buf.emplace(i);
        assert(LifetimeTracker::alive == 5);
        buf.pop();
        assert(LifetimeTracker::alive == 4);
        buf.pop();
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
            buf.emplace(i);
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
        buf.emplace(0);
        buf.emplace(1);
        buf.pop();
        buf.pop();
        assert(LifetimeTracker::alive == 0);
        for (int i = 0; i < 10; ++i)
            buf.emplace(i);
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
            buf.emplace(i);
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
            buf.emplace(i);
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
    buf.emplace(1);
    buf.emplace(2);
    buf.emplace(3);
    assert(buf[0].value == 1);
    assert(buf[1].value == 2);
    assert(buf[2].value == 3);
    std::cout << "testMoveOnlyEmplaceBack passed\n";
}

void testMoveOnlyPopFront() {
    CircularBuffer<MoveOnly> buf;
    buf.emplace(10);
    buf.emplace(20);
    buf.pop();
    assert(buf.size() == 1);
    assert(buf[0].value == 20);
    std::cout << "testMoveOnlyPopFront passed\n";
}

void testMoveOnlyGrowth() {
    CircularBuffer<MoveOnly> buf(4);
    for (int i = 0; i < 100; ++i)
        buf.emplace(i);
    assert(buf.size() == 100);
    for (int i = 0; i < 100; ++i)
        assert(buf[i].value == i);
    std::cout << "testMoveOnlyGrowth passed\n";
}

void testMoveOnlyWraparoundGrowth() {
    CircularBuffer<MoveOnly> buf(4);
    buf.emplace(0);
    buf.emplace(1);
    buf.pop();
    buf.pop();
    for (int i = 0; i < 10; ++i)
        buf.emplace(i);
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
            buf.emplace(round * 3 + i);
        for (int i = 0; i < 3; ++i) {
            assert(buf[0] == round * 3 + i);
            buf.pop();
        }
    }
    assert(buf.size() == 0);
    std::cout << "testInterleavedPushPop passed\n";
}

void testInterleavedLifetime() {
    LifetimeTracker::alive = 0;
    CircularBuffer<LifetimeTracker> buf;
    for (int i = 0; i < 100; ++i) {
        buf.emplace(i);
        if (i % 3 == 0)
            buf.pop();
        assert(LifetimeTracker::alive == (int)buf.size());
    }
    std::cout << "testInterleavedLifetime passed\n";
}

// -----------------------------------------------------------------------
// Push Back Tests
// -----------------------------------------------------------------------

void testPushBackLValue() {
    CircularBuffer<int> buf;
    int val = 42;
    buf.push(val);
    assert(buf.size() == 1);
    assert(buf[0] == 42);
    assert(val == 42); // original unchanged
    std::cout << "testPushBackLValue passed\n";
}

void testPushBackRValue() {
    CircularBuffer<int> buf;
    buf.push(42);
    assert(buf.size() == 1);
    assert(buf[0] == 42);
    std::cout << "testPushBackRValue passed\n";
}

void testPushBackMoveOnly() {
    CircularBuffer<MoveOnly> buf;
    MoveOnly val(99);
    buf.push(std::move(val));
    assert(buf.size() == 1);
    assert(buf[0].value == 99);
    assert(val.value == -1); // moved from
    std::cout << "testPushBackMoveOnly passed\n";
}

void testPushBackString() {
    CircularBuffer<std::string> buf;
    std::string s = "hello";
    buf.push(s);                    // lvalue — copy
    buf.push(std::string("world")); // rvalue — move
    assert(buf.size() == 2);
    assert(buf[0] == "hello");
    assert(buf[1] == "world");
    assert(s == "hello"); // original unchanged
    std::cout << "testPushBackString passed\n";
}

void testPushBackLValueDoesNotMove() {
    // lvalue push should copy, not move — original must remain valid
    CircularBuffer<std::string> buf;
    std::string s = "hello";
    buf.push(s);
    assert(s == "hello"); // must not have been moved from
    std::cout << "testPushBackLValueDoesNotMove passed\n";
}

void testPushBackLifetime() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        LifetimeTracker val(1);
        int before = LifetimeTracker::alive;
        buf.push(val); // copy — alive should increase by 1
        assert(LifetimeTracker::alive == before + 1);
        buf.push(std::move(val)); // move — alive should increase by 1
        assert(LifetimeTracker::alive == before + 2);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testPushBackLifetime passed\n";
}

void testPushBackGrowth() {
    CircularBuffer<int> buf(4);
    for (int i = 0; i < 100; ++i) {
        int val = i;
        buf.push(val); // lvalue
    }
    assert(buf.size() == 100);
    for (int i = 0; i < 100; ++i)
        assert(buf[i] == i);
    std::cout << "testPushBackGrowth passed\n";
}

// -----------------------------------------------------------------------
// Pull Tests
// -----------------------------------------------------------------------

void testPullBasic() {
    CircularBuffer<int> buf;
    buf.emplace(42);
    int val = buf.pull();
    assert(val == 42);
    assert(buf.size() == 0);
    std::cout << "testPullBasic passed\n";
}

void testPullFIFO() {
    CircularBuffer<int> buf;
    for (int i = 0; i < 10; ++i)
        buf.emplace(i);
    for (int i = 0; i < 10; ++i) {
        int val = buf.pull();
        assert(val == i);
    }
    assert(buf.size() == 0);
    std::cout << "testPullFIFO passed\n";
}

void testPullEmpty() {
    CircularBuffer<int> buf;
    bool threw = false;
    try {
        buf.pull();
    } catch (const std::runtime_error &) {
        threw = true;
    }
    assert(threw);
    std::cout << "testPullEmpty passed\n";
}

void testPullMoveOnly() {
    CircularBuffer<MoveOnly> buf;
    buf.emplace(99);
    MoveOnly val = buf.pull();
    assert(val.value == 99);
    assert(buf.size() == 0);
    std::cout << "testPullMoveOnly passed\n";
}

void testPullMoveOnlyFIFO() {
    CircularBuffer<MoveOnly> buf;
    for (int i = 0; i < 10; ++i)
        buf.emplace(i);
    for (int i = 0; i < 10; ++i) {
        MoveOnly val = buf.pull();
        assert(val.value == i);
    }
    assert(buf.size() == 0);
    std::cout << "testPullMoveOnlyFIFO passed\n";
}

void testPullString() {
    CircularBuffer<std::string> buf;
    buf.emplace("hello");
    buf.emplace("world");
    std::string a = buf.pull();
    std::string b = buf.pull();
    assert(a == "hello");
    assert(b == "world");
    assert(buf.size() == 0);
    std::cout << "testPullString passed\n";
}

void testPullLifetime() {
    LifetimeTracker::alive = 0;
    {
        CircularBuffer<LifetimeTracker> buf;
        for (int i = 0; i < 5; ++i)
            buf.emplace(i);
        assert(LifetimeTracker::alive == 5);
        {
            LifetimeTracker val = buf.pull();
            assert(LifetimeTracker::alive == 5); // pulled value still alive
            assert(buf.size() == 4);
        }
        assert(LifetimeTracker::alive == 4); // pulled value destroyed
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testPullLifetime passed\n";
}

void testPullDestroyedFromBuffer() {
    LifetimeTracker::alive = 0;
    CircularBuffer<LifetimeTracker> buf;
    for (int i = 0; i < 3; ++i)
        buf.emplace(i);
    assert(LifetimeTracker::alive == 3);
    {
        LifetimeTracker val = buf.pull(); // move out + destroy slot → still 3
        assert(LifetimeTracker::alive == 3);
        assert(buf.size() == 2);
        assert(val.id == 0);
    } // val destroyed → alive = 2
    assert(LifetimeTracker::alive == 2);
    std::cout << "testPullDestroyedFromBuffer passed\n";
}

void testPullWraparound() {
    CircularBuffer<int> buf(4);
    buf.emplace(1);
    buf.emplace(2);
    buf.pull();
    buf.pull();
    buf.emplace(3);
    buf.emplace(4);
    buf.emplace(5); // wraps around
    assert(buf.pull() == 3);
    assert(buf.pull() == 4);
    assert(buf.pull() == 5);
    assert(buf.size() == 0);
    std::cout << "testPullWraparound passed\n";
}

void testPullInterleavedWithPush() {
    CircularBuffer<int> buf(4);
    for (int round = 0; round < 10; ++round) {
        for (int i = 0; i < 3; ++i)
            buf.emplace(round * 3 + i);
        for (int i = 0; i < 3; ++i) {
            int val = buf.pull();
            assert(val == round * 3 + i);
        }
    }
    assert(buf.size() == 0);
    std::cout << "testPullInterleavedWithPush passed\n";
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

    testPushBackLValue();
    testPushBackRValue();
    testPushBackMoveOnly();
    testPushBackString();
    testPushBackLValueDoesNotMove();
    testPushBackLifetime();
    testPushBackGrowth();

    testPullBasic();
    testPullFIFO();
    testPullEmpty();
    testPullMoveOnly();
    testPullMoveOnlyFIFO();
    testPullString();
    testPullLifetime();
    testPullDestroyedFromBuffer();
    testPullWraparound();
    testPullInterleavedWithPush();

    std::cout << "\nAll CircularBuffer tests passed!\n";
    return 0;
}