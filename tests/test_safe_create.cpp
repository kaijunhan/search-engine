#include "safe_parser.h" // or wherever safeCreate lives
#include <cassert>
#include <cstdio>
#include <iostream>
#include <vector>

struct TestResult {
    int passed = 0;
    int failed = 0;
};

#define TEST(name)                                                                                 \
    void name(TestResult &result);                                                                 \
    struct Register_##name {                                                                       \
        Register_##name() { tests().push_back({#name, name}); }                                    \
    } register_##name;                                                                             \
    void name(TestResult &result)

struct TestEntry {
    const char *name;
    void (*fn)(TestResult &);
};
std::vector<TestEntry> &tests() {
    static std::vector<TestEntry> t;
    return t;
}

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "    FAIL: " << #cond << " line " << __LINE__ << "\n";                    \
            result.failed++;                                                                       \
            return;                                                                                \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        auto _a = (a);                                                                             \
        auto _b = (b);                                                                             \
        if (!(_a == _b)) {                                                                         \
            std::cerr << "    FAIL: " << #a << " == " << #b << " line " << __LINE__ << " (got "    \
                      << _a << " vs " << _b << ")\n";                                              \
            result.failed++;                                                                       \
            return;                                                                                \
        }                                                                                          \
    } while (0)

static Self::string sc(const char *s, char end = '\0') {
    return safeCreate(Self::string_view(s, strlen(s)), end);
}

// ---- basic acceptance ----

TEST(test_safecreate_simple_word) {
    auto r = sc("hello");
    CHECK_EQ(r.size(), 5u);
    CHECK(r == "hello");
    result.passed++;
}

TEST(test_safecreate_lowercases) {
    auto r = sc("Hello");
    CHECK(r == "hello");
    r = sc("WORLD");
    CHECK(r == "world");
    r = sc("MiXeD");
    CHECK(r == "mixed");
    result.passed++;
}

TEST(test_safecreate_punctuation_allowed) {
    auto r = sc("hello-world");
    CHECK(r == "hello-world");
    r = sc("foo.bar");
    CHECK(r == "foo.bar");
    r = sc("a.b.c");
    CHECK(r == "a.b.c");
    result.passed++;
}

TEST(test_safecreate_digits_allowed) {
    auto r = sc("hello42");
    CHECK(r == "hello42");
    r = sc("123");
    CHECK(r == "123");
    result.passed++;
}

// ---- rejection ----

TEST(test_safecreate_empty) {
    auto r = sc("");
    CHECK(r.empty());
    result.passed++;
}

TEST(test_safecreate_too_long) {
    Self::string long_word(65, 'a');
    auto r = safeCreate(Self::string_view(long_word.data(), long_word.size()));
    CHECK(r.empty());
    result.passed++;
}

TEST(test_safecreate_64_chars_ok) {
    Self::string at_limit(64, 'a');
    auto r = safeCreate(Self::string_view(at_limit.data(), at_limit.size()));
    CHECK_EQ(r.size(), 64u);
    result.passed++;
}

TEST(test_safecreate_unicode_rejected) {
    // UTF-8 multi-byte sequences contain bytes > 127, not in whitelist
    auto r = sc("café"); // 'é' = 0xC3 0xA9
    CHECK(r.empty());
    result.passed++;
}

TEST(test_safecreate_space_rejected) {
    auto r = sc("hello world");
    CHECK(r.empty());
    result.passed++;
}

TEST(test_safecreate_pure_punctuation_short_ok) {
    auto r = sc("..."); // 3 chars, no alnum — allowed by your rule
    CHECK(r == "...");
    result.passed++;
}

TEST(test_safecreate_pure_punctuation_long_rejected) {
    auto r = sc("...."); // 4 chars no alnum
    CHECK(r.empty());
    result.passed++;
}

// ---- entity decoding ----

TEST(test_safecreate_decode_amp) {
    auto r = sc("at&amp;t");
    CHECK(r == "at&t");
    result.passed++;
}

TEST(test_safecreate_decode_apos_numeric) {
    auto r = sc("don&#x27;t");
    CHECK(r == "don't");
    result.passed++;
}

TEST(test_safecreate_decode_apos_decimal) {
    auto r = sc("don&#39;t");
    CHECK(r == "don't");
    result.passed++;
}

TEST(test_safecreate_decode_quot) {
    auto r = sc("a&quot;b");
    CHECK(r == "a\"b");
    result.passed++;
}

TEST(test_em_dash) {
    auto r = sc("&#8211;");
    CHECK(r == "-");
    result.passed++;
}

TEST(test_apostrophe) {
    auto r = sc("&#039;");
    CHECK(r == "'");
    result.passed++;
}

TEST(test_safecreate_decode_lt_gt) {
    auto r = sc("a&lt;b&gt;c");
    CHECK(r == "a<b>c"); // assuming < and > are in your whitelist
    // if not, expect empty
    result.passed++;
}

TEST(test_safecreate_unknown_entity_passthrough) {
    auto r = sc("a&euro;b");
    CHECK(r == "a&euro;b");
    result.passed++;
}

TEST(test_safecreate_only_unknown_entity_passthrough) {
    auto r = sc("&euro;");
    CHECK(r == "&euro;");
    result.passed++;
}

TEST(test_safecreate_decode_amp_alone) {
    auto r = sc("&amp;");
    CHECK(r == "&");
    result.passed++;
}

// ---- end suffix ----

TEST(test_safecreate_with_end_suffix) {
    auto r = sc("hello", '\x01');
    CHECK_EQ(r.size(), 6u);
    CHECK(r[0] == 'h');
    CHECK(r[5] == '\x01');
    result.passed++;
}

TEST(test_safecreate_end_suffix_on_empty_input_returns_empty) {
    auto r = sc("", '\x01');
    CHECK(r.empty()); // empty input rejected before suffix added
    result.passed++;
}

// ---- mixed real-world ----

TEST(test_safecreate_url_path_token) {
    auto r = sc("foo/bar");
    CHECK(r == "foo/bar");
    result.passed++;
}

TEST(test_safecreate_email_token) {
    auto r = sc("user@example.com");
    CHECK(r == "user@example.com");
    result.passed++;
}

TEST(test_safecreate_decoded_lowercased) {
    // entity decodes to uppercase letter — should still lowercase
    auto r = sc("&#x41;BC"); // &#x41; = 'A'
    CHECK(r == "abc");
    result.passed++;
}

// ---- main ----

int main() {
    TestResult total;
    for (auto &t : tests()) {
        std::cout << "Running " << t.name << "...\n";
        TestResult r;
        t.fn(r);
        if (r.failed == 0 && r.passed > 0) {
            std::cout << "  OK\n";
            total.passed++;
        } else {
            std::cout << "  FAIL\n";
            total.failed++;
        }
    }
    std::cout << "\n" << total.passed << " passed, " << total.failed << " failed\n";
    return total.failed == 0 ? 0 : 1;
}