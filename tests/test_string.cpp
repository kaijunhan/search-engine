#include "StringLib.h"
#include <cassert>
#include <iostream>

// -----------------------------------------------------------------------
// Non-trivial test classes
// -----------------------------------------------------------------------

struct StringLifetimeTracker {
    static int alive;
    Self::string s;

    StringLifetimeTracker(const char *str) : s(str) { ++alive; }
    StringLifetimeTracker(const StringLifetimeTracker &o) : s(o.s) { ++alive; }
    ~StringLifetimeTracker() { --alive; }
};
int StringLifetimeTracker::alive = 0;

// -----------------------------------------------------------------------
// Constructor Tests
// -----------------------------------------------------------------------

void testDefaultConstructor() {
    Self::string s;
    assert(s.size() == 0);
    assert(s.empty());
    assert(s[0] == '\0');
    std::cout << "testDefaultConstructor passed\n";
}

void testCStringConstructor() {
    Self::string s("hello");
    assert(s.size() == 5);
    assert(s[0] == 'h');
    assert(s[4] == 'o');
    assert(s == "hello");
    std::cout << "testCStringConstructor passed\n";
}

void testCStringConstructorEmpty() {
    Self::string s("");
    assert(s.size() == 0);
    assert(s.empty());
    std::cout << "testCStringConstructorEmpty passed\n";
}

void testCStringNConstructor() {
    const char *buf = "hello world";
    Self::string s(buf, 5); // only first 5 chars
    assert(s.size() == 5);
    assert(s == "hello");
    std::cout << "testCStringNConstructor passed\n";
}

void testCopyConstructor() {
    Self::string a("hello");
    Self::string b(a);
    assert(b == "hello");
    assert(b.size() == a.size());
    // deep copy — modifying b should not affect a
    b.pushBack('!');
    assert(a == "hello");
    assert(b == "hello!");
    std::cout << "testCopyConstructor passed\n";
}

void testCopyAssignment() {
    Self::string a("hello");
    Self::string b("world");
    b = a;
    assert(b == "hello");
    // deep copy
    b.pushBack('!');
    assert(a == "hello");
    std::cout << "testCopyAssignment passed\n";
}

void testSelfAssignment() {
    Self::string s("hello");
    s = s;
    assert(s == "hello");
    assert(s.size() == 5);
    std::cout << "testSelfAssignment passed\n";
}

// -----------------------------------------------------------------------
// PushBack / PopBack Tests
// -----------------------------------------------------------------------

void testPushBack() {
    Self::string s;
    s.pushBack('h');
    s.pushBack('i');
    assert(s.size() == 2);
    assert(s == "hi");
    assert(s[2] == '\0'); // null terminator maintained
    std::cout << "testPushBack passed\n";
}

void testPushBackGrowth() {
    Self::string s;
    for (int i = 0; i < 100; ++i) {
        s.pushBack('a');
        assert(s[i] == 'a');
        assert(s[i + 1] == '\0'); // null terminator always valid
    }
    assert(s.size() == 100);
    std::cout << "testPushBackGrowth passed\n";
}

void testPopBack() {
    Self::string s("hello");
    s.popBack();
    assert(s.size() == 4);
    assert(s == "hell");
    assert(s[4] == '\0');
    s.popBack();
    assert(s == "hel");
    std::cout << "testPopBack passed\n";
}

void testPushPopInterleaved() {
    Self::string s("hi");
    s.pushBack('!');
    assert(s == "hi!");
    s.popBack();
    assert(s == "hi");
    s.popBack();
    assert(s == "h");
    s.pushBack('a');
    s.pushBack('t');
    assert(s == "hat");
    std::cout << "testPushPopInterleaved passed\n";
}

// -----------------------------------------------------------------------
// Append / += Tests
// -----------------------------------------------------------------------

void testAppendOperator() {
    Self::string a("hello");
    Self::string b(" world");
    a += b;
    assert(a == "hello world");
    assert(a.size() == 11);
    assert(b == " world"); // b unchanged
    std::cout << "testAppendOperator passed\n";
}

void testAppendToEmpty() {
    Self::string a;
    Self::string b("hello");
    a += b;
    assert(a == "hello");
    std::cout << "testAppendToEmpty passed\n";
}

void testAppendEmpty() {
    Self::string a("hello");
    Self::string b;
    a += b;
    assert(a == "hello");
    assert(a.size() == 5);
    std::cout << "testAppendEmpty passed\n";
}

void testAppendBufPtr() {
    Self::string s("hello");
    const char *extra = " world";
    s.append(extra, extra + 6);
    assert(s == "hello world");
    assert(s.size() == 11);
    std::cout << "testAppendBufPtr passed\n";
}

void testAppendNullTerminatorMaintained() {
    Self::string a("foo");
    Self::string b("bar");
    a += b;
    assert(a.cstr()[6] == '\0');
    std::cout << "testAppendNullTerminatorMaintained passed\n";
}

// -----------------------------------------------------------------------
// Comparison Tests
// -----------------------------------------------------------------------

void testEquality() {
    Self::string a("hello");
    Self::string b("hello");
    Self::string c("world");
    assert(a == b);
    assert(!(a == c));
    assert(a != c);
    std::cout << "testEquality passed\n";
}

void testEqualityDifferentLengths() {
    Self::string a("hello");
    Self::string b("hell");
    assert(a != b);
    assert(!(a == b));
    std::cout << "testEqualityDifferentLengths passed\n";
}

void testLessThan() {
    Self::string a("apple");
    Self::string b("banana");
    assert(a < b);
    assert(!(b < a));
    assert(!(a < a));
    std::cout << "testLessThan passed\n";
}

void testLessThanPrefix() {
    Self::string a("hell");
    Self::string b("hello");
    assert(a < b);
    assert(!(b < a));
    std::cout << "testLessThanPrefix passed\n";
}

void testGreaterThan() {
    Self::string a("zebra");
    Self::string b("apple");
    assert(a > b);
    assert(!(b > a));
    std::cout << "testGreaterThan passed\n";
}

void testLessEqualGreaterEqual() {
    Self::string a("hello");
    Self::string b("hello");
    Self::string c("world");
    assert(a <= b);
    assert(a >= b);
    assert(a <= c);
    assert(c >= a);
    std::cout << "testLessEqualGreaterEqual passed\n";
}

// -----------------------------------------------------------------------
// Find Tests
// -----------------------------------------------------------------------

void testFindString() {
    Self::string s("hello world");
    Self::string sub("world");
    size_t pos = s.find(sub);
    assert(pos == 6);
    std::cout << "testFindString passed\n";
}

void testFindStringNotFound() {
    Self::string s("hello world");
    Self::string sub("xyz");
    assert(s.find(sub) == Self::string::npos);
    std::cout << "testFindStringNotFound passed\n";
}

void testFindStringWithPos() {
    Self::string s("abcabc");
    Self::string sub("abc");
    assert(s.find(sub, 1) == 3); // skip first occurrence
    std::cout << "testFindStringWithPos passed\n";
}

void testFindCString() {
    Self::string s("hello world");
    assert(s.find("world") == 6);
    assert(s.find("xyz") == Self::string::npos);
    std::cout << "testFindCString passed\n";
}

void testFindCharacter() {
    Self::string s("hello world");
    char c = 'o';
    assert(s.find(c) == 4);
}

void testFindFirstOf() {
    Self::string s("hello world");
    Self::string chars("aeiou");
    assert(s.find_first_of(chars) == 1); // 'e' at index 1
    std::cout << "testFindFirstOf passed\n";
}

void testFindFirstOfCString() {
    Self::string s("hello world");
    assert(s.find_first_of("aeiou") == 1);
    std::cout << "testFindFirstOfCString passed\n";
}

void testFindFirstOfNotFound() {
    Self::string s("hello");
    Self::string chars("xyz");
    assert(s.find_first_of(chars) == Self::string::npos);
    std::cout << "testFindFirstOfNotFound passed\n";
}

void testFindFirstNotOfStringBasic() {
    Self::string s("aaab");
    Self::string chars("a");
    assert(s.find_first_not_of(chars) == 3);
    std::cout << "testFindFirstNotOfStringBasic passed\n";
}

void testFindFirstNotOfCStringBasic() {
    Self::string s("   hello");
    assert(s.find_first_not_of(" ") == 3);
    std::cout << "testFindFirstNotOfCStringBasic passed\n";
}

void testFindFirstNotOfAllMatch() {
    Self::string s("aaaa");
    assert(s.find_first_not_of("a") == Self::string::npos);
    std::cout << "testFindFirstNotOfAllMatch passed\n";
}

void testFindFirstNotOfEmptyCharset() {
    Self::string s("abc");
    Self::string empty;
    assert(s.find_first_not_of(empty) == 0);
    assert(s.find_first_not_of("") == 0);
    std::cout << "testFindFirstNotOfEmptyCharset passed\n";
}

void testFindFirstNotOfWithPos() {
    Self::string s("aaab");
    assert(s.find_first_not_of("a", 2) == 3);
    assert(s.find_first_not_of("ab", 2) == Self::string::npos);
    std::cout << "testFindFirstNotOfWithPos passed\n";
}

void testFindFirstNotOfOnEmptyString() {
    Self::string s;
    assert(s.find_first_not_of("a") == Self::string::npos);
    assert(s.find_first_not_of("") == Self::string::npos);
    std::cout << "testFindFirstNotOfOnEmptyString passed\n";
}

void testFindFirstNotOfPosOutOfRange() {
    Self::string s("abc");
    assert(s.find_first_not_of("a", s.size()) == Self::string::npos);
    assert(s.find_first_not_of("a", s.size() + 5) == Self::string::npos);
    std::cout << "testFindFirstNotOfPosOutOfRange passed\n";
}

// -----------------------------------------------------------------------
// RFind Tests
// -----------------------------------------------------------------------

void testReverseFindString() {
    Self::string s("hello world");
    Self::string sub("world");
    size_t pos = s.rfind(sub);
    assert(pos == 6);
    std::cout << "testReverseFindString passed\n";
}

void testReverseFindStringNotFound() {
    Self::string s("hello world");
    Self::string sub("xyz");
    assert(s.rfind(sub) == Self::string::npos);
    std::cout << "testReverseFindStringNotFound passed\n";
}

void testReverseFindStringWithPos() {
    Self::string s("abcabc");
    Self::string sub("abc");
    assert(s.rfind(sub, 2) == 0); // skip last occurrence
    std::cout << "testReverseFindStringWithPos passed\n";
}

void testReverseFindCharacter() {
    Self::string s("hello world");
    char c = 'o';
    size_t pos = s.rfind(c);
    assert(pos == 7);
}

void testReverseFindCString() {
    Self::string s("hello world");
    assert(s.rfind("world") == 6);
    assert(s.rfind("xyz") == Self::string::npos);
    std::cout << "testReverseFindCString passed\n";
}

// -----------------------------------------------------------------------
// Substr Tests
// -----------------------------------------------------------------------

void testSubstr() {
    Self::string s("hello world");
    Self::string sub = s.substr(6, 5);
    assert(sub == "world");
    assert(sub.size() == 5);
    std::cout << "testSubstr passed\n";
}

void testSubstrFromStart() {
    Self::string s("hello world");
    Self::string sub = s.substr(0, 5);
    assert(sub == "hello");
    std::cout << "testSubstrFromStart passed\n";
}

void testSubstrSingleChar() {
    Self::string s("hello");
    Self::string sub = s.substr(1, 1);
    assert(sub == "e");
    assert(sub.size() == 1);
    std::cout << "testSubstrSingleChar passed\n";
}

void testSubstrDefaultLenFromMiddle() {
    Self::string s("alpha beta gamma");
    size_t first_space = s.find(' ');
    assert(first_space != Self::string::npos);

    Self::string remainder = s.substr(first_space + 1);
    assert(remainder == "beta gamma");
    assert(remainder.size() == 10);
    std::cout << "testSubstrDefaultLenFromMiddle passed\n";
}

// -----------------------------------------------------------------------
// Iterator Tests
// -----------------------------------------------------------------------

void testIterators() {
    Self::string s("hello");
    std::string result;
    for (const char c : s) {
        result += c;
    }
    assert(result == "hello");
    std::cout << "testIterators passed\n";
}

void testIteratorEmpty() {
    Self::string s;
    int count = 0;
    for (const char c : s) {
        (void)c;
        ++count;
    }
    assert(count == 0);
    std::cout << "testIteratorEmpty passed\n";
}

// -----------------------------------------------------------------------
// Null Terminator Invariant Tests
// -----------------------------------------------------------------------

void testNullTerminatorAfterAllOps() {
    Self::string s("hello");
    assert(s.cstr()[5] == '\0');

    s.pushBack('!');
    assert(s.cstr()[6] == '\0');

    s.popBack();
    assert(s.cstr()[5] == '\0');

    Self::string other(" world");
    s += other;
    assert(s.cstr()[s.size()] == '\0');

    std::cout << "testNullTerminatorAfterAllOps passed\n";
}

// -----------------------------------------------------------------------
// Large / Stress Tests
// -----------------------------------------------------------------------

void testLargeAppend() {
    Self::string s;
    for (int i = 0; i < 1000; ++i) {
        s.pushBack('a');
    }
    assert(s.size() == 1000);
    assert(s.cstr()[1000] == '\0');
    for (size_t i = 0; i < s.size(); ++i) {
        assert(s[i] == 'a');
    }
    std::cout << "testLargeAppend passed\n";
}

void testManyCopyAssignments() {
    Self::string base("hello world this is a long string");
    Self::string copy;
    for (int i = 0; i < 100; ++i) {
        copy = base;
        assert(copy == base);
        assert(copy.cstr()[copy.size()] == '\0');
    }
    std::cout << "testManyCopyAssignments passed\n";
}

// -----------------------------------------------------------------------
// Reserve / Resize Tests
// -----------------------------------------------------------------------

void testReserve() {
    Self::string s;
    s.reserve(100);
    assert(s.size() == 0); // size unchanged
    assert(s.empty());
    // should not shrink
    s.reserve(10);
    std::cout << "testReserve passed\n";
}

void testReservePreservesContents() {
    Self::string s("hello");
    s.reserve(100);
    assert(s == "hello");
    assert(s.size() == 5);
    assert(s.cstr()[5] == '\0');
    std::cout << "testReservePreservesContents passed\n";
}

void testResizeGrow() {
    Self::string s("hello");
    s.resize(10, 'x');
    assert(s.size() == 10);
    assert(s[0] == 'h');
    assert(s[4] == 'o');
    assert(s[5] == 'x');
    assert(s[9] == 'x');
    assert(s.cstr()[10] == '\0');
    std::cout << "testResizeGrow passed\n";
}

void testResizeShrink() {
    Self::string s("hello world");
    s.resize(5);
    assert(s.size() == 5);
    assert(s == "hello");
    assert(s.cstr()[5] == '\0');
    std::cout << "testResizeShrink passed\n";
}

void testResizeToZero() {
    Self::string s("hello");
    s.resize(0);
    assert(s.size() == 0);
    assert(s.empty());
    assert(s.cstr()[0] == '\0');
    std::cout << "testResizeToZero passed\n";
}

void testResizeDefaultFill() {
    Self::string s("hi");
    s.resize(5); // default fill is '\0'
    assert(s.size() == 5);
    assert(s[0] == 'h');
    assert(s[1] == 'i');
    assert(s[2] == '\0');
    assert(s[3] == '\0');
    assert(s[4] == '\0');
    std::cout << "testResizeDefaultFill passed\n";
}

void testReserveAfterPushBack() {
    Self::string s;
    s.reserve(1000);
    for (int i = 0; i < 100; ++i) {
        s.pushBack('a');
    }
    // should not have reallocated
    assert(s.size() == 100);
    assert(s.cstr()[100] == '\0');
    std::cout << "testReserveAfterPushBack passed\n";
}

int main() {
    // Constructor tests
    testDefaultConstructor();
    testCStringConstructor();
    testCStringConstructorEmpty();
    testCStringNConstructor();
    testCopyConstructor();
    testCopyAssignment();
    testSelfAssignment();

    // PushBack / PopBack
    testPushBack();
    testPushBackGrowth();
    testPopBack();
    testPushPopInterleaved();

    // Append
    testAppendOperator();
    testAppendToEmpty();
    testAppendEmpty();
    testAppendBufPtr();
    testAppendNullTerminatorMaintained();

    // Comparisons
    testEquality();
    testEqualityDifferentLengths();
    testLessThan();
    testLessThanPrefix();
    testGreaterThan();
    testLessEqualGreaterEqual();

    // Find
    testFindString();
    testFindStringNotFound();
    testFindStringWithPos();
    testFindCharacter();
    testFindCString();
    testFindFirstOf();
    testFindFirstOfCString();
    testFindFirstOfNotFound();
    testFindFirstNotOfStringBasic();
    testFindFirstNotOfCStringBasic();
    testFindFirstNotOfAllMatch();
    testFindFirstNotOfEmptyCharset();
    testFindFirstNotOfWithPos();
    testFindFirstNotOfOnEmptyString();
    testFindFirstNotOfPosOutOfRange();

    // RFind
    testReverseFindString();
    testReverseFindStringNotFound();
    testReverseFindCharacter();
    testReverseFindStringWithPos();
    testReverseFindCString();

    // Substr
    testSubstr();
    testSubstrFromStart();
    testSubstrSingleChar();
    testSubstrDefaultLenFromMiddle();

    // Iterators
    testIterators();
    testIteratorEmpty();

    // Null terminator invariant
    testNullTerminatorAfterAllOps();

    // Stress
    testLargeAppend();
    testManyCopyAssignments();

    // Resize/reserve
    testReserve();
    testReservePreservesContents();
    testResizeGrow();
    testResizeShrink();
    testResizeToZero();
    testResizeDefaultFill();
    testReserveAfterPushBack();

    std::cout << "\nAll string tests passed!\n\n";
    return 0;
}