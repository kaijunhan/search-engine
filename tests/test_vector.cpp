#include "VectorLib.h"
#include <cassert>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <unistd.h>

void testDefaultConstructor() {
    Self::vector<int> v;
    assert(v.size() == 0);
    assert(v.capacity() == 0);
    assert(v.empty());
    std::cout << "testDefaultConstructor passed\n";
}

void testResizeConstructor() {
    Self::vector<int> v(5);
    assert(v.size() == 5);
    assert(v.capacity() == 5);
    // default constructed ints should be 0
    for (size_t i = 0; i < v.size(); ++i) {
        assert(v[i] == 0);
    }
    std::cout << "testResizeConstructor passed\n";
}

void testFillConstructor() {
    Self::vector<int> v(5, 42);
    assert(v.size() == 5);
    for (size_t i = 0; i < v.size(); ++i) {
        assert(v[i] == 42);
    }
    std::cout << "testFillConstructor passed\n";
}

void testCopyConstructor() {
    Self::vector<int> v(5, 7);
    Self::vector<int> copy(v);
    assert(copy.size() == v.size());
    assert(copy.capacity() == v.capacity());
    for (size_t i = 0; i < v.size(); ++i) {
        assert(copy[i] == v[i]);
    }
    // ensure deep copy
    copy[0] = 999;
    assert(v[0] == 7);
    std::cout << "testCopyConstructor passed\n";
}

void testCopyAssignment() {
    Self::vector<int> v(5, 7);
    Self::vector<int> other;
    other = v;
    assert(other.size() == v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        assert(other[i] == v[i]);
    }
    // ensure deep copy
    other[0] = 999;
    assert(v[0] == 7);
    // self assignment
    v = v;
    assert(v.size() == 5);
    std::cout << "testCopyAssignment passed\n";
}

void testMoveConstructor() {
    Self::vector<int> v(5, 3);
    Self::vector<int> moved(std::move(v));
    assert(moved.size() == 5);
    for (size_t i = 0; i < moved.size(); ++i) {
        assert(moved[i] == 3);
    }
    // v should be left in default state
    assert(v.size() == 0);
    assert(v.capacity() == 0);
    assert(v.data() == nullptr);
    std::cout << "testMoveConstructor passed\n";
}

void testMoveAssignment() {
    Self::vector<int> v(5, 3);
    Self::vector<int> moved;
    moved = std::move(v);
    assert(moved.size() == 5);
    for (size_t i = 0; i < moved.size(); ++i) {
        assert(moved[i] == 3);
    }
    assert(v.size() == 0);
    assert(v.data() == nullptr);
    // self move
    moved = std::move(moved);
    assert(moved.size() == 5);
    std::cout << "testMoveAssignment passed\n";
}

void testPushBack() {
    Self::vector<int> v;
    for (int i = 0; i < 10; ++i) {
        v.pushBack(i);
    }
    assert(v.size() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(v[i] == i);
    }
    std::cout << "testPushBack passed\n";
}

void testPushBackMove() {
    Self::vector<std::string> v;
    std::string s = "hello";
    v.pushBack(std::move(s));
    assert(v.size() == 1);
    assert(v[0] == "hello");
    assert(s.empty()); // moved from
    std::cout << "testPushBackMove passed\n";
}

void testEmplaceBack() {
    Self::vector<std::string> v;
    v.emplaceBack(5, 'a'); // constructs "aaaaa" in place
    assert(v.size() == 1);
    assert(v[0] == "aaaaa");
    std::cout << "testEmplaceBack passed\n";
}

void testPopBack() {
    Self::vector<int> v(5, 1);
    v.popBack();
    assert(v.size() == 4);
    v.popBack();
    assert(v.size() == 3);
    std::cout << "testPopBack passed\n";
}

void testReserve() {
    Self::vector<int> v;
    v.reserve(100);
    assert(v.capacity() == 100);
    assert(v.size() == 0);
    // reserve less than current should do nothing
    v.reserve(10);
    assert(v.capacity() == 100);
    std::cout << "testReserve passed\n";
}

void testReservePreservesElements() {
    Self::vector<int> v;
    for (int i = 0; i < 5; ++i)
        v.pushBack(i);
    v.reserve(100);
    assert(v.size() == 5);
    for (int i = 0; i < 5; ++i) {
        assert(v[i] == i);
    }
    std::cout << "testReservePreservesElements passed\n";
}

void testBack() {
    Self::vector<int> v;
    v.pushBack(1);
    v.pushBack(2);
    v.pushBack(3);
    assert(v.back() == 3);
    v.popBack();
    assert(v.back() == 2);
    std::cout << "testBack passed\n";
}

void testIterators() {
    Self::vector<int> v;
    for (int i = 0; i < 5; ++i)
        v.pushBack(i);
    int expected = 0;
    for (auto it = v.begin(); it != v.end(); ++it) {
        assert(*it == expected++);
    }
    // range based for
    expected = 0;
    for (const auto &x : v) {
        assert(x == expected++);
    }
    std::cout << "testIterators passed\n";
}

// test with a non-trivial type to catch destructor/constructor bugs
void testWithStrings() {
    Self::vector<std::string> v;
    for (int i = 0; i < 20; ++i) {
        v.pushBack(std::to_string(i));
    }
    assert(v.size() == 20);
    for (int i = 0; i < 20; ++i) {
        assert(v[i] == std::to_string(i));
    }
    // copy
    Self::vector<std::string> copy = v;
    assert(copy.size() == 20);
    copy[0] = "modified";
    assert(v[0] == "0"); // original unchanged
    std::cout << "testWithStrings passed\n";
}

void testGrowth() {
    // push enough to trigger multiple reallocations
    Self::vector<int> v;
    for (int i = 0; i < 1000; ++i) {
        v.pushBack(i);
    }
    assert(v.size() == 1000);
    for (int i = 0; i < 1000; ++i) {
        assert(v[i] == i);
    }
    std::cout << "testGrowth passed\n";
}

// -----------------------------------------------------------------------
// Non-trivial test classes
// -----------------------------------------------------------------------

// Tracks constructor/destructor calls to detect double-free or missed calls
struct LifetimeTracker {
    static int alive;
    int id;

    LifetimeTracker() : id(alive++) {}
    LifetimeTracker(int id) : id(id) { ++alive; }
    LifetimeTracker(const LifetimeTracker &other) : id(other.id) { ++alive; }
    LifetimeTracker(LifetimeTracker &&other) noexcept : id(other.id) {
        ++alive;
        other.id = -1;
    }
    ~LifetimeTracker() { --alive; }

    LifetimeTracker &operator=(const LifetimeTracker &other) {
        id = other.id;
        return *this;
    }
    LifetimeTracker &operator=(LifetimeTracker &&other) noexcept {
        id = other.id;
        other.id = -1;
        return *this;
    }
};
int LifetimeTracker::alive = 0;

// Owns a real file descriptor — tests that move doesn't duplicate/close fd
struct FileOwner {
    int fd;
    std::string path;

    FileOwner() : fd(-1), path("") {}

    explicit FileOwner(const std::string &path) : path(path) {
        fd = open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        assert(fd != -1);
    }

    // no copy
    FileOwner(const FileOwner &) = delete;
    FileOwner &operator=(const FileOwner &) = delete;

    // move transfers ownership
    FileOwner(FileOwner &&other) noexcept : fd(other.fd), path(std::move(other.path)) {
        other.fd = -1;
    }

    FileOwner &operator=(FileOwner &&other) noexcept {
        if (this != &other) {
            if (fd != -1)
                close(fd);
            fd = other.fd;
            path = std::move(other.path);
            other.fd = -1;
        }
        return *this;
    }

    ~FileOwner() {
        if (fd != -1) {
            close(fd);
            fd = -1;
        }
    }

    bool isValid() const { return fd != -1; }

    void write(const std::string &s) {
        ftruncate(fd, 0);       // clear file
        lseek(fd, 0, SEEK_SET); // seek to start
        ::write(fd, s.c_str(), s.size());
    }

    std::string read() {
        lseek(fd, 0, SEEK_SET);
        char buf[256] = {};
        ::read(fd, buf, sizeof(buf));
        return std::string(buf);
    }
};

// Detects if an object is moved-from by tracking move state
struct MoveDetector {
    bool moved_from = false;
    int value;

    MoveDetector() : value(0) {}
    explicit MoveDetector(int v) : value(v) {}
    MoveDetector(const MoveDetector &o) : moved_from(false), value(o.value) {}
    MoveDetector(MoveDetector &&o) noexcept : moved_from(false), value(o.value) {
        o.moved_from = true;
    }
    MoveDetector &operator=(MoveDetector &&o) noexcept {
        value = o.value;
        o.moved_from = true;
        moved_from = false;
        return *this;
    }
};

// -----------------------------------------------------------------------
// Tests
// -----------------------------------------------------------------------

void testLifetimeOnPushBack() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 10; ++i) {
            v.pushBack(LifetimeTracker(i));
        }
        assert(LifetimeTracker::alive == 10);
    }
    // all destructors should have been called
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnPushBack passed\n";
}

void testLifetimeOnReserve() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i) {
            v.pushBack(LifetimeTracker(i));
        }
        assert(LifetimeTracker::alive == 5);
        // force reallocation
        v.reserve(100);
        // still exactly 5 alive — no duplicates, no missing
        assert(LifetimeTracker::alive == 5);
        // ids preserved after move
        for (int i = 0; i < 5; ++i) {
            assert(v[i].id == i);
        }
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnReserve passed\n";
}

void testLifetimeOnGrowth() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        // push 1000 elements, triggering many reallocations
        for (int i = 0; i < 1000; ++i) {
            v.pushBack(LifetimeTracker(i));
            // alive should always equal number of elements in vector
            assert(LifetimeTracker::alive == (int)v.size());
        }
        assert(LifetimeTracker::alive == 1000);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnGrowth passed\n";
}

void testLifetimeOnPopBack() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 5);
        v.popBack();
        assert(LifetimeTracker::alive == 4);
        v.popBack();
        assert(LifetimeTracker::alive == 3);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnPopBack passed\n";
}

void testLifetimeOnCopy() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 5);
        {
            Self::vector<LifetimeTracker> copy = v;
            assert(LifetimeTracker::alive == 10); // both v and copy alive
        }
        // copy destroyed, only v remains
        assert(LifetimeTracker::alive == 5);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testLifetimeOnCopy passed\n";
}

void testLifetimeOnMove() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 5);
        {
            Self::vector<LifetimeTracker> moved = std::move(v);
            // move should not create new objects
            assert(LifetimeTracker::alive == 5);
            assert(v.size() == 0);
        }
        // moved destroyed
        assert(LifetimeTracker::alive == 0);
    }
    std::cout << "testLifetimeOnMove passed\n";
}

void testFileDescriptorValidAfterResize() {
    Self::vector<FileOwner> v;

    // emplace 3 file owners
    v.emplaceBack("/tmp/test_vec_fd_0.txt");
    v.emplaceBack("/tmp/test_vec_fd_1.txt");
    v.emplaceBack("/tmp/test_vec_fd_2.txt");

    // write to each before resize
    v[0].write("hello0");
    v[1].write("hello1");
    v[2].write("hello2");

    // force many reallocations
    v.reserve(1000);

    // fds should still be valid after reallocation
    for (size_t i = 0; i < v.size(); ++i) {
        assert(v[i].isValid());
        std::string expected = "hello" + std::to_string(i);
        assert(v[i].read() == expected);
    }

    // write after resize still works
    v[0].write("world");
    assert(v[0].read() == "world");

    // cleanup
    for (size_t i = 0; i < v.size(); ++i) {
        unlink(v[i].path.c_str());
    }

    std::cout << "testFileDescriptorValidAfterResize passed\n";
}

void testFileDescriptorNotDuplicatedOnMove() {
    Self::vector<FileOwner> v;
    v.emplaceBack("/tmp/test_vec_fd_move.txt");
    int original_fd = v[0].fd;

    Self::vector<FileOwner> moved = std::move(v);

    // fd should be the same value, not a new one
    assert(moved[0].fd == original_fd);
    // original vector should have no valid fds
    assert(v.size() == 0);

    assert(moved[0].isValid());
    unlink(moved[0].path.c_str());

    std::cout << "testFileDescriptorNotDuplicatedOnMove passed\n";
}

void testMoveSourceIsMovedFrom() {
    Self::vector<MoveDetector> v;
    for (int i = 0; i < 5; ++i)
        v.emplaceBack(i);

    // after reserve, elements should have been moved, not copied
    // moved-from sources should be marked
    // we verify this by checking values are preserved in destination
    v.reserve(100);
    for (int i = 0; i < 5; ++i) {
        assert(v[i].value == i);
        assert(!v[i].moved_from); // destination should NOT be moved-from
    }

    std::cout << "testMoveSourceIsMovedFrom passed\n";
}

void testNoExtraConstructionsOnPushBack() {
    LifetimeTracker::alive = 0;

    Self::vector<LifetimeTracker> v;
    v.reserve(10); // pre-reserve so no reallocation

    int before = LifetimeTracker::alive;
    v.pushBack(LifetimeTracker(42));
    // exactly one more object alive (the temp is destroyed, the stored one is constructed)
    assert(LifetimeTracker::alive == before + 1);
    assert(v.back().id == 42);

    std::cout << "testNoExtraConstructionsOnPushBack passed\n";
}

void testEmplaceBackNoExtraCopy() {
    LifetimeTracker::alive = 0;

    Self::vector<LifetimeTracker> v;
    v.reserve(10);

    int before = LifetimeTracker::alive;
    v.emplaceBack(99);
    // emplaceBack constructs directly in place — exactly 1 new object
    assert(LifetimeTracker::alive == before + 1);
    assert(v.back().id == 99);

    std::cout << "testEmplaceBackNoExtraCopy passed\n";
}

void testReserveZero() {
    Self::vector<int> v;
    v.reserve(0);
    assert(v.capacity() == 0);
    assert(v.size() == 0);
    std::cout << "testReserveZero passed\n";
}

void testResizeConstructorZero() {
    Self::vector<int> v(0);
    assert(v.size() == 0);
    assert(v.empty());
    std::cout << "testResizeConstructorZero passed\n";
}

void testSelfAssignmentWithFileOwner() {
    Self::vector<FileOwner> v;
    v.emplaceBack("/tmp/test_self_assign.txt");
    int original_fd = v[0].fd;
    v = std::move(v);
    assert(v[0].fd == original_fd);
    assert(v[0].isValid());
    unlink(v[0].path.c_str());
    std::cout << "testSelfAssignmentWithFileOwner passed\n";
}

void testCopyAssignmentLifetime() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));

        Self::vector<LifetimeTracker> other;
        for (int i = 0; i < 3; ++i)
            other.pushBack(LifetimeTracker(i));

        assert(LifetimeTracker::alive == 8);
        other = v;
        assert(LifetimeTracker::alive == 10);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testCopyAssignmentLifetime passed\n";
}

void testMoveAssignmentDestroysExisting() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));

        Self::vector<LifetimeTracker> other;
        for (int i = 0; i < 3; ++i)
            other.pushBack(LifetimeTracker(i));

        assert(LifetimeTracker::alive == 8);
        other = std::move(v);
        assert(LifetimeTracker::alive == 5);
        assert(v.size() == 0);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testMoveAssignmentDestroysExisting passed\n";
}

void testPushBackSelfReference() {
    Self::vector<int> v;
    v.pushBack(1);
    v.pushBack(2);
    v.pushBack(v[0]);
    assert(v.size() == 3);
    assert(v[2] == 1);
    std::cout << "testPushBackSelfReference passed\n";
}

void testInterleavedPushPopLifetime() {
    LifetimeTracker::alive = 0;
    Self::vector<LifetimeTracker> v;
    for (int i = 0; i < 100; ++i) {
        v.pushBack(LifetimeTracker(i));
        if (i % 3 == 0)
            v.popBack();
        assert(LifetimeTracker::alive == (int)v.size());
    }
    std::cout << "testInterleavedPushPopLifetime passed\n";
}

void testFillConstructorNonTrivial() {
    LifetimeTracker::alive = 0;
    {
        LifetimeTracker proto(42);
        Self::vector<LifetimeTracker> v(1000, proto);
        assert(v.size() == 1000);
        assert(LifetimeTracker::alive == 1001);
        for (size_t i = 0; i < v.size(); ++i) {
            assert(v[i].id == 42);
        }
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testFillConstructorNonTrivial passed\n";
}

void testPopBackToZeroLifetime() {
    LifetimeTracker::alive = 0;
    Self::vector<LifetimeTracker> v;
    for (int i = 0; i < 5; ++i)
        v.pushBack(LifetimeTracker(i));
    assert(LifetimeTracker::alive == 5);

    while (!v.empty()) {
        v.popBack();
        assert(LifetimeTracker::alive == (int)v.size());
    }

    assert(LifetimeTracker::alive == 0);
    assert(v.size() == 0);
    assert(v.empty());
    std::cout << "testPopBackToZeroLifetime passed\n";
}

void testResizeGrow() {
    Self::vector<int> v;
    v.pushBack(1);
    v.pushBack(2);
    v.resize(5);
    assert(v.size() == 5);
    assert(v[0] == 1);
    assert(v[1] == 2);
    assert(v[2] == 0);
    assert(v[3] == 0);
    assert(v[4] == 0);
    std::cout << "testResizeGrow passed\n";
}

void testResizeShrink() {
    Self::vector<int> v;
    for (int i = 0; i < 5; ++i)
        v.pushBack(i);
    v.resize(3);
    assert(v.size() == 3);
    assert(v[0] == 0);
    assert(v[1] == 1);
    assert(v[2] == 2);
    std::cout << "testResizeShrink passed\n";
}

void testResizeToZero() {
    Self::vector<int> v;
    for (int i = 0; i < 5; ++i)
        v.pushBack(i);
    v.resize(0);
    assert(v.size() == 0);
    assert(v.empty());
    std::cout << "testResizeToZero passed\n";
}

void testResizeSame() {
    Self::vector<int> v;
    v.pushBack(42);
    v.resize(1);
    assert(v.size() == 1);
    assert(v[0] == 42);
    std::cout << "testResizeSame passed\n";
}

void testResizeWithFillValue() {
    Self::vector<int> v;
    v.pushBack(1);
    v.resize(5, 99);
    assert(v.size() == 5);
    assert(v[0] == 1);
    assert(v[1] == 99);
    assert(v[2] == 99);
    assert(v[3] == 99);
    assert(v[4] == 99);
    std::cout << "testResizeWithFillValue passed\n";
}

void testResizeShrinkLifetime() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 10; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 10);
        v.resize(3);
        assert(LifetimeTracker::alive == 3); // 7 destroyed
        assert(v.size() == 3);
        assert(v[0].id == 0);
        assert(v[1].id == 1);
        assert(v[2].id == 2);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testResizeShrinkLifetime passed\n";
}

void testResizeGrowLifetime() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 3; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 3);
        v.resize(8);
        assert(LifetimeTracker::alive == 8); // 5 new default constructed
        assert(v.size() == 8);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testResizeGrowLifetime passed\n";
}

void testResizeToZeroLifetime() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 5);
        v.resize(0);
        assert(LifetimeTracker::alive == 0);
        assert(v.empty());
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testResizeToZeroLifetime passed\n";
}

void testResizeBeyondCapacity() {
    Self::vector<int> v;
    v.reserve(3);
    v.pushBack(1);
    v.pushBack(2);
    // resize beyond capacity — must reallocate
    v.resize(100, 7);
    assert(v.size() == 100);
    assert(v[0] == 1);
    assert(v[1] == 2);
    for (int i = 2; i < 100; ++i) {
        assert(v[i] == 7);
    }
    std::cout << "testResizeBeyondCapacity passed\n";
}

void testResizeThenPushBack() {
    Self::vector<int> v;
    v.resize(5, 42);
    assert(v.size() == 5);
    v.pushBack(99);
    assert(v.size() == 6);
    assert(v[5] == 99);
    for (int i = 0; i < 5; ++i) {
        assert(v[i] == 42);
    }
    std::cout << "testResizeThenPushBack passed\n";
}

// -----------------------------------------------------------------------
// Insert Tests
// -----------------------------------------------------------------------

void testInsertAtBegin() {
    Self::vector<int> v;
    v.pushBack(3);
    v.pushBack(4);
    v.pushBack(5);

    int arr[] = {0, 1, 2};
    v.insert(v.begin(), arr, arr + 3);

    assert(v.size() == 6);
    for (int i = 0; i < 6; ++i)
        assert(v[i] == i);
    std::cout << "testInsertAtBegin passed\n";
}

void testInsertAtEnd() {
    Self::vector<int> v;
    v.pushBack(0);
    v.pushBack(1);
    v.pushBack(2);

    int arr[] = {3, 4, 5};
    v.insert(v.end(), arr, arr + 3);

    assert(v.size() == 6);
    for (int i = 0; i < 6; ++i)
        assert(v[i] == i);
    std::cout << "testInsertAtEnd passed\n";
}

void testInsertInMiddle() {
    Self::vector<int> v;
    v.pushBack(0);
    v.pushBack(1);
    v.pushBack(4);
    v.pushBack(5);

    int arr[] = {2, 3};
    v.insert(v.begin() + 2, arr, arr + 2);

    assert(v.size() == 6);
    for (int i = 0; i < 6; ++i)
        assert(v[i] == i);
    std::cout << "testInsertInMiddle passed\n";
}

void testInsertEmpty() {
    Self::vector<int> v;
    v.pushBack(1);
    v.pushBack(2);

    int arr[] = {99};
    auto *ret = v.insert(v.begin() + 1, arr, arr); // empty range
    assert(v.size() == 2);
    assert(v[0] == 1);
    assert(v[1] == 2);
    assert(ret == v.begin() + 1);
    std::cout << "testInsertEmpty passed\n";
}

void testInsertIntoEmptyVector() {
    Self::vector<int> v;
    int arr[] = {1, 2, 3};
    v.insert(v.begin(), arr, arr + 3);
    assert(v.size() == 3);
    for (int i = 0; i < 3; ++i)
        assert(v[i] == i + 1);
    std::cout << "testInsertIntoEmptyVector passed\n";
}

void testInsertTriggersRealloc() {
    Self::vector<int> v;
    v.reserve(3);
    v.pushBack(0);
    v.pushBack(1);
    v.pushBack(2);
    assert(v.capacity() == 3);

    // inserting 3 more forces reallocation
    int arr[] = {3, 4, 5};
    v.insert(v.end(), arr, arr + 3);

    assert(v.size() == 6);
    for (int i = 0; i < 6; ++i)
        assert(v[i] == i);
    std::cout << "testInsertTriggersRealloc passed\n";
}

void testInsertReturnsCorrectIterator() {
    Self::vector<int> v;
    v.pushBack(1);
    v.pushBack(2);
    v.pushBack(3);

    int arr[] = {10, 20};
    auto *ret = v.insert(v.begin() + 1, arr, arr + 2);

    assert(*ret == 10);
    assert(ret == v.begin() + 1);
    std::cout << "testInsertReturnsCorrectIterator passed\n";
}

void testInsertLifetimeAtBegin() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        for (int i = 3; i < 6; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 3);

        Self::vector<LifetimeTracker> src;
        for (int i = 0; i < 3; ++i)
            src.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 6);

        v.insert(v.begin(), src.begin(), src.end());
        assert(LifetimeTracker::alive == 9); // v has 6, src has 3
        assert(v.size() == 6);
        for (int i = 0; i < 6; ++i)
            assert(v[i].id == i);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testInsertLifetimeAtBegin passed\n";
}

void testInsertLifetimeInMiddle() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        v.pushBack(LifetimeTracker(0));
        v.pushBack(LifetimeTracker(3));
        assert(LifetimeTracker::alive == 2);

        Self::vector<LifetimeTracker> src;
        src.pushBack(LifetimeTracker(1));
        src.pushBack(LifetimeTracker(2));
        assert(LifetimeTracker::alive == 4);

        v.insert(v.begin() + 1, src.begin(), src.end());
        assert(LifetimeTracker::alive == 6); // v has 4, src has 2
        assert(v.size() == 4);
        for (int i = 0; i < 4; ++i)
            assert(v[i].id == i);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testInsertLifetimeInMiddle passed\n";
}

void testInsertLifetimeTriggersRealloc() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        v.reserve(2);
        v.pushBack(LifetimeTracker(0));
        v.pushBack(LifetimeTracker(3));
        assert(LifetimeTracker::alive == 2);
        assert(v.capacity() == 2);

        Self::vector<LifetimeTracker> src;
        src.pushBack(LifetimeTracker(1));
        src.pushBack(LifetimeTracker(2));
        assert(LifetimeTracker::alive == 4);

        // forces realloc since capacity == 2 and we insert 2 more
        v.insert(v.begin() + 1, src.begin(), src.end());
        assert(LifetimeTracker::alive == 6);
        assert(v.size() == 4);
        for (int i = 0; i < 4; ++i)
            assert(v[i].id == i);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testInsertLifetimeTriggersRealloc passed\n";
}

void testInsertNoExtraConstructions() {
    LifetimeTracker::alive = 0;
    {
        Self::vector<LifetimeTracker> v;
        v.reserve(10);
        for (int i = 0; i < 5; ++i)
            v.pushBack(LifetimeTracker(i));
        assert(LifetimeTracker::alive == 5);

        Self::vector<LifetimeTracker> src;
        src.pushBack(LifetimeTracker(10));
        src.pushBack(LifetimeTracker(11));
        int before = LifetimeTracker::alive;

        v.insert(v.begin() + 2, src.begin(), src.end());
        // exactly 2 new objects constructed from src
        assert(LifetimeTracker::alive == before + 2);
    }
    assert(LifetimeTracker::alive == 0);
    std::cout << "testInsertNoExtraConstructions passed\n";
}

void testInsertMoveDetector() {
    Self::vector<MoveDetector> v;
    v.reserve(10);
    for (int i = 0; i < 3; ++i)
        v.emplaceBack(i);

    Self::vector<MoveDetector> src;
    src.emplaceBack(10);
    src.emplaceBack(11);

    v.insert(v.begin() + 1, src.begin(), src.end());

    // inserted elements should not be moved-from
    assert(!v[1].moved_from);
    assert(!v[2].moved_from);
    assert(v[1].value == 10);
    assert(v[2].value == 11);
    std::cout << "testInsertMoveDetector passed\n";
}

void testInsertLarge() {
    Self::vector<int> v;
    for (int i = 0; i < 100; ++i)
        v.pushBack(i + 100);

    Self::vector<int> src;
    for (int i = 0; i < 100; ++i)
        src.pushBack(i);

    v.insert(v.begin(), src.begin(), src.end());

    assert(v.size() == 200);
    for (int i = 0; i < 200; ++i)
        assert(v[i] == i);
    std::cout << "testInsertLarge passed\n";
}

void testInsertPreservesExistingElements() {
    Self::vector<std::string> v;
    v.pushBack("hello");
    v.pushBack("world");

    std::string arr[] = {"foo", "bar", "baz"};
    v.insert(v.begin() + 1, arr, arr + 3);

    assert(v.size() == 5);
    assert(v[0] == "hello");
    assert(v[1] == "foo");
    assert(v[2] == "bar");
    assert(v[3] == "baz");
    assert(v[4] == "world");
    std::cout << "testInsertPreservesExistingElements passed\n";
}

int main() {
    testDefaultConstructor();
    testResizeConstructor();
    testFillConstructor();
    testCopyConstructor();
    testCopyAssignment();
    testMoveConstructor();
    testMoveAssignment();
    testPushBack();
    testPushBackMove();
    testEmplaceBack();
    testPopBack();
    testReserve();
    testReservePreservesElements();
    testBack();
    testIterators();
    testWithStrings();
    testGrowth();
    testLifetimeOnPushBack();
    testLifetimeOnReserve();
    testLifetimeOnGrowth();
    testLifetimeOnPopBack();
    testLifetimeOnCopy();
    testLifetimeOnMove();
    testFileDescriptorValidAfterResize();
    testFileDescriptorNotDuplicatedOnMove();
    testMoveSourceIsMovedFrom();
    testNoExtraConstructionsOnPushBack();
    testEmplaceBackNoExtraCopy();
    testReserveZero();
    testResizeConstructorZero();
    testSelfAssignmentWithFileOwner();
    testCopyAssignmentLifetime();
    testMoveAssignmentDestroysExisting();
    testPushBackSelfReference();
    testInterleavedPushPopLifetime();
    testFillConstructorNonTrivial();
    testPopBackToZeroLifetime();

    testResizeGrow();
    testResizeShrink();
    testResizeToZero();
    testResizeSame();
    testResizeWithFillValue();
    testResizeShrinkLifetime();
    testResizeGrowLifetime();
    testResizeToZeroLifetime();
    testResizeBeyondCapacity();
    testResizeThenPushBack();

    testInsertAtBegin();
    testInsertAtEnd();
    testInsertInMiddle();
    testInsertEmpty();
    testInsertIntoEmptyVector();
    testInsertTriggersRealloc();
    testInsertReturnsCorrectIterator();
    testInsertLifetimeAtBegin();
    testInsertLifetimeInMiddle();
    testInsertLifetimeTriggersRealloc();
    testInsertNoExtraConstructions();
    testInsertMoveDetector();
    testInsertLarge();
    testInsertPreservesExistingElements();

    std::cout << "\nAll tests passed!\n\n";
    return 0;
}