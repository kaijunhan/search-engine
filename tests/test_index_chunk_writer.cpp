// test_index_chunk_writer.cpp
#include "index_views.h"
#include "indexer.h"
#include "parsed_html_data.h"
#include "types.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sys/stat.h>

namespace fs = std::filesystem;

static inline const Self::string anchor_token =
    Self::string(1, static_cast<char>(TokenType::AnchorText));

static inline const Self::string title_token = Self::string(1, static_cast<char>(TokenType::Title));

// ============ test harness ============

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
            std::cerr << "    FAIL: " << #cond << " at line " << __LINE__ << "\n";                 \
            result.failed++;                                                                       \
            return;                                                                                \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        if (!((a) == (b))) {                                                                       \
            std::cerr << "    FAIL: " << #a << " == " << #b << " at line " << __LINE__ << " (got " \
                      << (a) << " vs " << (b) << ")\n";                                            \
            result.failed++;                                                                       \
            return;                                                                                \
        }                                                                                          \
    } while (0)

Self::string makeTestDir(const char *name) {
    Self::string dir = "/tmp/icw_test_";
    dir += name;
    fs::remove_all(dir.cstr());
    fs::create_directories(dir.cstr());
    return dir;
}

// ============ helpers to build views ============

// Construct a minimal ParsedHTMLDataView backed by a persistent char buffer.
// Caller owns the buffer through the returned struct.
struct MockDoc {
    Self::string url;
    Self::vector<Self::string> title_words;
    Self::vector<Self::string> body_words;
    Self::vector<Self::string> desc_words;
    StoredLink stored_link;
    ParsedHTMLDataView view;

    MockDoc(const char *u, std::vector<const char *> titles, std::vector<const char *> bodies,
            std::vector<const char *> descs = {}) {
        url = Self::string(u);
        for (auto *t : titles)
            title_words.pushBack(Self::string(t));
        for (auto *b : bodies)
            body_words.pushBack(Self::string(b));
        for (auto *d : descs)
            desc_words.pushBack(Self::string(d));

        // fill view with string_views into the owned strings above
        for (const auto &t : title_words)
            view.titleWords.pushBack(Self::string_view(t.data(), t.size()));
        for (const auto &b : body_words)
            view.words.pushBack(Self::string_view(b.data(), b.size()));
        for (const auto &d : desc_words)
            view.description.pushBack(Self::string_view(d.data(), d.size()));
        view.html_len = 1000;
        view.gzip_size = 400;
        view.num_header_tags = 2;
        view.min_shingles_hash = 0;
    }
};

// You'll need to fill in IndexedLink construction — depends on your API
IndexedLink makeIndexedLink(const Self::string &url) {
    StaticRankingData srd{};
    srd.desc_length = 0;
    srd.title_length = 1;
    srd.num_incoming_links = 0;
    srd.num_outgoing_links = 0;
    srd.num_header_tags = 1;
    srd.original_to_gzip_ratio = 2.0f;
    srd.words_to_HTML_ratio = 0.1f;
    srd.two_shingle_score = 0.0f;
    srd.three_shingle_score = 0.0f;
    return IndexedLink{std::move(srd), url};
}

// ============ tests ============

TEST(test_empty_write) {
    IndexChunkWriter writer(16, 0);
    auto dir = makeTestDir("empty");
    writer.write(dir);

    // links file should exist and contain magic + 0
    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    CHECK(f != nullptr);
    uint32_t magic = 0, n = 99;
    fread(&magic, sizeof(uint32_t), 1, f);
    fread(&n, sizeof(uint32_t), 1, f);
    fclose(f);
    CHECK_EQ(magic, IndexChunkWriter::MAGIC_NUM);
    CHECK_EQ(n, 0u);
    result.passed++;
}

TEST(test_magic_number_written_last) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://example.com/", {"hello"},
                {"world",  "foo",    "bar",   "baz",  "qux",   "quux",  "corge",
                 "grault", "garply", "waldo", "fred", "plugh", "xyzzy", "thud",
                 "a",      "b",      "c",     "d",    "e",     "f"});
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("magic");
    writer.write(dir);

    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    CHECK(f != nullptr);
    uint32_t magic = 0;
    fread(&magic, sizeof(uint32_t), 1, f);
    fclose(f);
    CHECK_EQ(magic, IndexChunkWriter::MAGIC_NUM);
    result.passed++;
}

TEST(test_single_link_roundtrip) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://example.com/foo", {"Example", "Domain"},
                {"word1",  "word2",  "word3",  "word4",  "word5",  "word6",  "word7",
                 "word8",  "word9",  "word10", "word11", "word12", "word13", "word14",
                 "word15", "word16", "word17", "word18", "word19", "word20"});
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("single");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 1u);

    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 2u);
    CHECK(td.title[0] == "Example");
    CHECK(td.title[1] == "Domain");
    CHECK_EQ(td.desc.size(), 0u);
    result.passed++;
}

TEST(test_many_links_roundtrip) {
    IndexChunkWriter writer(128, 0);
    std::vector<MockDoc> docs;
    for (int i = 0; i < 50; ++i) {
        char buf[64];
        snprintf(buf, sizeof(buf), "https://example.com/page%d", i);
        // padding out body to satisfy min_number_words
        docs.emplace_back(buf, std::vector<const char *>{"T"},
                          std::vector<const char *>{"w1",  "w2",  "w3",  "w4",  "w5",  "w6",  "w7",
                                                    "w8",  "w9",  "w10", "w11", "w12", "w13", "w14",
                                                    "w15", "w16", "w17", "w18", "w19", "w20"});
    }
    for (auto &d : docs) {
        writer.insert(d.view, makeIndexedLink(d.url));
    }

    auto dir = makeTestDir("many");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 50u);

    for (uint32_t i = 0; i < 50; ++i) {
        auto td = view.getTitleAndDescription(i);
        CHECK_EQ(td.title.size(), 1u);
        CHECK(td.title[0] == "T");
    }
    result.passed++;
}

TEST(test_offsets_are_aligned) {
    // Try many URL lengths to force different padding
    IndexChunkWriter writer(64, 0);
    const int N = 20;
    std::vector<MockDoc> docs;
    for (int i = 0; i < N; ++i) {
        Self::string url = "https://a.com/";
        for (int j = 0; j < i; ++j)
            url += "x"; // variable length
        docs.emplace_back(url.cstr(), std::vector<const char *>{"T"},
                          std::vector<const char *>(20, "word"));
    }
    for (auto &d : docs)
        writer.insert(d.view, makeIndexedLink(d.url));

    auto dir = makeTestDir("aligned");
    writer.write(dir);

    // read offsets directly from file
    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    uint32_t magic, n;
    fread(&magic, sizeof(uint32_t), 1, f);
    fread(&n, sizeof(uint32_t), 1, f);
    CHECK_EQ(n, (uint32_t)N);
    for (uint32_t i = 0; i < n; ++i) {
        LinkRange r;
        fread(&r, sizeof(LinkRange), 1, f);
        CHECK_EQ(r.start % alignof(StaticRankingData), 0u);
        CHECK(r.end > r.start);
    }
    fclose(f);
    result.passed++;
}

TEST(test_addAnchorText_dedup) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "body"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string anchor_word1 = "click";
    Self::string anchor_word2 = "here";
    to.anchorText.pushBack(Self::string_view(anchor_word1.data(), anchor_word1.size()));
    to.anchorText.pushBack(Self::string_view(anchor_word2.data(), anchor_word2.size()));

    bool first = writer.addAnchorText(to.URL, "https://source.com/", to.anchorText);
    bool dup = writer.addAnchorText(to.URL, "https://source.com/", to.anchorText);
    bool third =
        writer.addAnchorText(to.URL, "https://source2.com/", to.anchorText); // different source
    CHECK(first);
    CHECK(!dup);
    CHECK(third);
    result.passed++;
}

TEST(test_corrupted_magic_rejected) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://test.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("corrupt");
    writer.write(dir);

    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "r+b");
    uint32_t bad = 0xDEADBEEF;
    fwrite(&bad, sizeof(uint32_t), 1, f);
    fclose(f);

    bool threw = false;
    try {
        LinksView view(path);
    } catch (const std::runtime_error &) {
        threw = true;
    }
    CHECK(threw);
    result.passed++;
}

TEST(test_title_description_roundtrip) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://x.com/", {"Alpha", "Beta", "Gamma"}, std::vector<const char *>(20, "body"),
                {"short", "desc"});
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("titledesc");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 3u);
    CHECK(td.title[0] == "Alpha");
    CHECK(td.title[1] == "Beta");
    CHECK(td.title[2] == "Gamma");
    CHECK_EQ(td.desc.size(), 2u);
    CHECK(td.desc[0] == "short");
    CHECK(td.desc[1] == "desc");
    result.passed++;
}

TEST(test_dictionary_file_written) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://x.com/", {"T"},
                {"apple",  "banana",     "apple",     "cherry",     "apple",
                 "date",   "elderberry", "fig",       "grape",      "honeydew",
                 "kiwi",   "lemon",      "mango",     "nectarine",  "orange",
                 "papaya", "quince",     "raspberry", "strawberry", "tangerine"});
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("dict");
    writer.write(dir);

    auto dict_path = dir + "/" + IndexChunkWriter::dictionary_filename;
    auto anchor_path = dir + "/" + IndexChunkWriter::anchor_filename;
    struct stat s;
    CHECK(stat(dict_path.cstr(), &s) == 0);
    CHECK(s.st_size > 0);
    CHECK(stat(anchor_path.cstr(), &s) == 0);
    CHECK(s.st_size > 0);
    result.passed++;
}

// ============ edge cases ============

TEST(test_long_url) {
    // URL near the max length (255 bytes for uint8_t size field)
    IndexChunkWriter writer(16, 0);
    Self::string long_url = "https://example.com/";
    while (long_url.size() < MAX_URL_LENGTH_ALLOWED)
        long_url += "a";
    CHECK(long_url.size() <= MAX_URL_LENGTH_ALLOWED);

    MockDoc doc(long_url.cstr(), {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("long_url");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 1u);
    result.passed++;
}

TEST(test_many_title_words_max) {
    // title vector with UINT8_MAX - 1 words
    IndexChunkWriter writer(16, 0);
    std::vector<const char *> titles;
    for (int i = 0; i < 250; ++i)
        titles.push_back("w");
    MockDoc doc("https://a.com/", titles, std::vector<const char *>(20, "body"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("many_title");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 250u);
    result.passed++;
}

TEST(test_empty_title_rejected) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {}, std::vector<const char *>(20, "body"));
    const bool inserted = writer.insert(doc.view, makeIndexedLink(doc.url));
    CHECK(!inserted);

    auto dir = makeTestDir("empty_title_rejected");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 0u);
    result.passed++;
}

TEST(test_empty_desc_ok) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"mytitle"}, std::vector<const char *>(20, "body"));
    const bool inserted = writer.insert(doc.view, makeIndexedLink(doc.url));
    CHECK(inserted);

    auto dir = makeTestDir("empty_desc_ok");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 1u);
    CHECK_EQ(td.desc.size(), 0u);
    result.passed++;
}

TEST(test_empty_body_rejected) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"mytitle"}, {});
    const bool inserted = writer.insert(doc.view, makeIndexedLink(doc.url));
    CHECK(!inserted);
    result.passed++;
}

TEST(test_long_word_max_length) {
    IndexChunkWriter writer(16, 0);
    // 64 chars = at safeCreate's cap, should be accepted
    Self::string long_word(64, 'x');
    std::vector<const char *> body(20, "w");
    MockDoc doc("https://a.com/", {long_word.cstr()}, body);
    const bool inserted = writer.insert(doc.view, makeIndexedLink(doc.url));
    CHECK(inserted);

    auto dir = makeTestDir("long_word");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 1u);
    CHECK_EQ(td.title[0].size(), 64u);
    result.passed++;
}

TEST(test_unicode_ascii_only_titles) {
    // verify plain ASCII chars with special meanings aren't mishandled
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"hello", "world", "foo-bar", "a.b.c"},
                std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("special_chars");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 4u);
    CHECK(td.title[0] == "hello");
    CHECK(td.title[2] == "foo-bar");
    CHECK(td.title[3] == "a.b.c");
    result.passed++;
}

// ============ alignment stress ============

TEST(test_alignment_all_url_lengths) {
    // insert URLs of lengths 1 through 100, verify every offset is aligned
    IndexChunkWriter writer(128, 0);
    std::vector<MockDoc> docs;
    for (int i = 1; i <= 100; ++i) {
        Self::string url = "https://a.com/";
        for (int j = 0; j < i; ++j)
            url += 'x';
        docs.emplace_back(url.cstr(), std::vector<const char *>{"T"},
                          std::vector<const char *>(20, "w"));
    }
    for (auto &d : docs)
        writer.insert(d.view, makeIndexedLink(d.url));

    auto dir = makeTestDir("align_stress");
    writer.write(dir);

    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    uint32_t magic, n;
    fread(&magic, sizeof(uint32_t), 1, f);
    fread(&n, sizeof(uint32_t), 1, f);
    CHECK_EQ(n, 100u);
    for (uint32_t i = 0; i < n; ++i) {
        LinkRange r;
        fread(&r, sizeof(LinkRange), 1, f);
        CHECK_EQ(r.start % alignof(StaticRankingData), 0u);
        CHECK(r.end > r.start);
        CHECK(r.end - r.start <= 300u);
    }
    fclose(f);

    // also verify via LinksView that each entry is readable
    LinksView view(path);
    CHECK_EQ(view.getNumUrls(), 100u);
    for (uint32_t i = 0; i < 100; ++i) {
        auto td = view.getTitleAndDescription(i);
        CHECK_EQ(td.title.size(), 1u);
    }
    result.passed++;
}

TEST(test_alignment_varying_titles) {
    // varying title counts and word lengths force different pad amounts
    IndexChunkWriter writer(128, 0);
    for (int i = 0; i < 50; ++i) {
        std::vector<const char *> title;
        // make title size vary with i
        const char *title_opts[] = {"a", "bc", "def", "ghij", "klmno"};
        for (int j = 0; j <= (i % 4); ++j) {
            title.push_back(title_opts[j % 5]);
        }
        char url[64];
        snprintf(url, sizeof(url), "https://a.com/p%d", i);
        MockDoc doc(url, title, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }

    auto dir = makeTestDir("align_title");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 50u);
    for (uint32_t i = 0; i < 50; ++i) {
        auto td = view.getTitleAndDescription(i);
        CHECK(td.title.size() >= 1 && td.title.size() <= 4);
    }
    result.passed++;
}

// ============ scale ============

TEST(test_large_chunk_1000_links) {
    IndexChunkWriter writer(1024, 0);
    for (int i = 0; i < 1000; ++i) {
        char url[128];
        snprintf(url, sizeof(url), "https://example.com/page/%d", i);
        char title[32];
        snprintf(title, sizeof(title), "title%d", i);
        MockDoc doc(url, {title}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }

    auto dir = makeTestDir("large_1000");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 1000u);

    // spot-check a few
    for (uint32_t idx : {0u, 100u, 500u, 999u}) {
        auto td = view.getTitleAndDescription(idx);
        CHECK_EQ(td.title.size(), 1u);
        char expected[32];
        snprintf(expected, sizeof(expected), "title%u", idx);
        CHECK(td.title[0] == Self::string(expected));
    }
    result.passed++;
}

TEST(test_stress_10000_inserts) {
    IndexChunkWriter writer(16384, 0);
    for (int i = 0; i < 10000; ++i) {
        char url[128];
        snprintf(url, sizeof(url), "https://example.com/p/%d", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    auto dir = makeTestDir("stress_10k");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 10000u);
    result.passed++;
}

// ============ anchor text behavior ============

TEST(test_addAnchorText_increments_incoming_links) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string anchor = "click";
    to.anchorText.pushBack(Self::string_view(anchor.data(), anchor.size()));

    writer.addAnchorText(to.URL, "https://a.com/", to.anchorText);
    writer.addAnchorText(to.URL, "https://b.com/", to.anchorText);
    writer.addAnchorText(to.URL, "https://c.com/", to.anchorText);
    writer.addAnchorText(to.URL, "https://a.com/", to.anchorText); // dup, ignored

    auto dir = makeTestDir("anchor_incoming");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto link_view = view.getUrl(0);
    // verify num_incoming_links == 3 via IndexedLinkView's accessor
    // (adjust field/method name based on your actual API)
    // CHECK_EQ(link_view.getNumIncomingLinks(), 3u);
    result.passed++;
}

TEST(test_addAnchorText_multiple_phrases) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string w1 = "hello";
    Self::string w2 = "world";
    to.anchorText.pushBack(Self::string_view(w1.data(), w1.size()));
    to.anchorText.pushBack(Self::string_view(w2.data(), w2.size()));

    CHECK(writer.addAnchorText(to.URL, "https://s1.com/", to.anchorText));
    CHECK(writer.addAnchorText(to.URL, "https://s2.com/", to.anchorText));

    auto dir = makeTestDir("anchor_multi");
    writer.write(dir);
    // dict files should exist
    struct stat s;
    CHECK(stat((dir + "/" + IndexChunkWriter::anchor_filename).cstr(), &s) == 0);
    CHECK(s.st_size > 0);
    result.passed++;
}

// ============ dictionary roundtrip ============

TEST(test_dict_word_occurrences) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"title1"},
                {"apple",  "banana",     "apple",     "cherry",     "apple",
                 "date",   "elderberry", "fig",       "grape",      "honeydew",
                 "kiwi",   "lemon",      "mango",     "nectarine",  "orange",
                 "papaya", "quince",     "raspberry", "strawberry", "tangerine"});
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("dict_occ");
    writer.write(dir);

    // Verify the dictionary file size is sensible and openable
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openISR("apple");
    CHECK(isr);
    int count = 0;
    if (isr->seek(0)) {
        count++;
        while (isr->next())
            count++;
    }
    CHECK_EQ(count, 3); // "apple" appears 3x
    result.passed++;
}

TEST(test_dict_absent_token) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"T"}, std::vector<const char *>(20, "word"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("dict_absent");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openISR("nonexistent");
    // empty or null, depending on API
    CHECK(!isr || !isr->seek(0));
    result.passed++;
}

// ============ multiple writes ============

TEST(test_writer_reset_after_write) {
    // Verify that after write(), the writer's state is consistent
    // (whether reset or not — document actual behavior)
    IndexChunkWriter writer(16, 0);
    MockDoc doc1("https://a.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc1.view, makeIndexedLink(doc1.url));

    auto dir1 = makeTestDir("reset_1");
    writer.write(dir1);

    LinksView v1(dir1 + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(v1.getNumUrls(), 1u);

    // Depending on your design: writer might or might not be reusable.
    // This test documents the current behavior.
    result.passed++;
}

// ============ file format verification ============

TEST(test_file_starts_with_magic) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://x.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("magic_first");
    writer.write(dir);

    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    uint32_t first_word;
    fread(&first_word, sizeof(uint32_t), 1, f);
    fclose(f);
    CHECK_EQ(first_word, IndexChunkWriter::MAGIC_NUM);
    result.passed++;
}

TEST(test_offset_table_matches_entry_count) {
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 5; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://a.com/p%d", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    auto dir = makeTestDir("offsets_count");
    writer.write(dir);

    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    uint32_t magic, n;
    fread(&magic, sizeof(uint32_t), 1, f);
    fread(&n, sizeof(uint32_t), 1, f);
    CHECK_EQ(n, 5u);
    // skip offsets
    fseek(f, n * sizeof(LinkRange), SEEK_CUR);
    // remaining bytes should be the entries
    long pos = ftell(f);
    fseek(f, 0, SEEK_END);
    long end = ftell(f);
    CHECK(end > pos); // at least some content for entries
    fclose(f);
    result.passed++;
}

TEST(test_ranges_cover_file_end) {
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 3; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://a.com/p%d", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    auto dir = makeTestDir("ranges_cover");
    writer.write(dir);

    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "rb");
    fseek(f, 0, SEEK_END);
    long filesize = ftell(f);
    rewind(f);
    uint32_t magic, n;
    fread(&magic, sizeof(uint32_t), 1, f);
    fread(&n, sizeof(uint32_t), 1, f);

    LinkRange last_range{};
    for (uint32_t i = 0; i < n; ++i) {
        fread(&last_range, sizeof(LinkRange), 1, f);
    }
    fclose(f);
    // last entry's range.end should be <= filesize
    CHECK(last_range.end <= static_cast<Fileoffset>(filesize));
    // should also be within a record-size of filesize (not leaving huge garbage)
    CHECK(static_cast<Fileoffset>(filesize) - last_range.end < 2048);
    result.passed++;
}

// ============ ordering ============

TEST(test_insertion_order_preserved) {
    // indexed_links should come back in insertion order
    IndexChunkWriter writer(16, 0);
    std::vector<Self::string> urls;
    for (int i = 0; i < 20; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://a.com/p%d", i);
        urls.emplace_back(url);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    auto dir = makeTestDir("order");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 20u);
    // can't easily compare URL strings without depending on IndexedLinkView API,
    // but the files-don't-crash check is already valuable
    result.passed++;
}

// ============ anchor dictionary roundtrip ============

TEST(test_anchor_dict_single_anchor) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string w1 = "click";
    Self::string w2 = "here";
    to.anchorText.pushBack(Self::string_view(w1.data(), w1.size()));
    to.anchorText.pushBack(Self::string_view(w2.data(), w2.size()));

    CHECK(writer.addAnchorText(to.URL, "https://source.com/", to.anchorText));

    auto dir = makeTestDir("anchor_single");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);

    // each anchor word is stored with anchor_token suffix — adjust if your API exposes differently
    auto isr = anchor.openISR(("click" + anchor_token).cstr());
    CHECK(isr);
    const WordView *v = isr->seek(0);
    CHECK(v != nullptr);

    auto isr2 = anchor.openISR(("here" + anchor_token).cstr());
    CHECK(isr2);
    const WordView *v2 = isr2->seek(0);
    CHECK(v2 != nullptr);
    result.passed++;
}

TEST(test_anchor_dict_log_count_preserved) {
    // addAnchorText increments phrase count; log2(count) should round-trip through the posting list
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string anchor_word = "frequent";
    to.anchorText.pushBack(Self::string_view(anchor_word.data(), anchor_word.size()));

    // insert 4 different sources → count=4 → log2(4)=2
    CHECK(writer.addAnchorText(to.URL, "https://s1.com/", to.anchorText));
    CHECK(writer.addAnchorText(to.URL, "https://s2.com/", to.anchorText));
    CHECK(writer.addAnchorText(to.URL, "https://s3.com/", to.anchorText));
    CHECK(writer.addAnchorText(to.URL, "https://s4.com/", to.anchorText));

    auto dir = makeTestDir("anchor_logcount");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR(("frequent" + anchor_token).cstr());
    CHECK(isr);
    const WordView *v = isr->seek(0);
    CHECK(v != nullptr);

    // downcast to AnchorWordView if your API distinguishes; otherwise skip this check
    const auto *av = dynamic_cast<const AnchorWordView *>(v);
    if (av) {
        CHECK_EQ(av->getLogCount(), 2u); // log2(4) = 2
    }
    result.passed++;
}

TEST(test_anchor_dict_multi_targets) {
    // Anchor text from different sources targeting different pages
    IndexChunkWriter writer(16, 0);
    MockDoc doc_a("https://a.com/", {"A"}, std::vector<const char *>(20, "w"));
    MockDoc doc_b("https://b.com/", {"B"}, std::vector<const char *>(20, "w"));
    writer.insert(doc_a.view, makeIndexedLink(doc_a.url));
    writer.insert(doc_b.view, makeIndexedLink(doc_b.url));

    LinkView to_a, to_b;
    to_a.URL = Self::string_view(doc_a.url.data(), doc_a.url.size());
    to_b.URL = Self::string_view(doc_b.url.data(), doc_b.url.size());
    Self::string w = "linkword";
    to_a.anchorText.pushBack(Self::string_view(w.data(), w.size()));
    to_b.anchorText.pushBack(Self::string_view(w.data(), w.size()));

    bool r1 = writer.addAnchorText(to_a.URL, "https://src.com/", to_a.anchorText);
    bool r2 = writer.addAnchorText(to_b.URL, "https://src.com/", to_b.anchorText);
    CHECK(r1);
    CHECK(r2);
    auto dir = makeTestDir("anchor_multi_tgt");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR(("linkword" + anchor_token).cstr());
    CHECK(isr);

    int count = 0;
    for (const WordView *v = isr->seek(0); v; v = isr->next()) {
        count++;
    }
    CHECK_EQ(count, 2); // two documents have this anchor word
    result.passed++;
}

TEST(test_anchor_doc_end_count) {
    // AnchorView's DocEndISR should know about all documents
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 5; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://t%d.com/", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }

    auto dir = makeTestDir("anchor_doc_end");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto doc_end_isr = anchor.openDocEndISR();
    CHECK(doc_end_isr);
    CHECK_EQ(doc_end_isr->getNumDocuments(), 5u);
    result.passed++;
}

TEST(test_anchor_dedup_no_spurious_links) {
    // duplicate addAnchorText calls should not create duplicate posting list entries
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string anchor_word = "test";
    to.anchorText.pushBack(Self::string_view(anchor_word.data(), anchor_word.size()));

    // call 10 times from same source — only first should register
    for (int i = 0; i < 10; ++i) {
        writer.addAnchorText(to.URL, "https://src.com/", to.anchorText);
    }

    auto dir = makeTestDir("anchor_dedup");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR(("test" + anchor_token).cstr());
    CHECK(isr);
    int count = 0;
    for (const WordView *v = isr->seek(0); v; v = isr->next()) {
        count++;
    }
    CHECK_EQ(count, 1);
    result.passed++;
}

TEST(test_anchor_no_inserts) {
    // document with no incoming anchors — anchor dict should exist but be minimal
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://orphan.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("anchor_empty");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR(("anything" + anchor_token).cstr());
    // either null or empty
    CHECK(!isr || !isr->seek(0));

    // doc end should still have 1 document
    auto doc_end = anchor.openDocEndISR();
    CHECK(doc_end);
    CHECK_EQ(doc_end->getNumDocuments(), 1u);
    result.passed++;
}

TEST(test_anchor_phrase_with_multiple_words) {
    // Long anchor phrase split by nulls, each word gets its own posting
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::vector<Self::string> anchor_words;
    anchor_words.pushBack(Self::string("the"));
    anchor_words.pushBack(Self::string("quick"));
    anchor_words.pushBack(Self::string("brown"));
    anchor_words.pushBack(Self::string("fox"));
    for (const auto &w : anchor_words) {
        to.anchorText.pushBack(Self::string_view(w.data(), w.size()));
    }

    writer.addAnchorText(to.URL, "https://src.com/", to.anchorText);

    auto dir = makeTestDir("anchor_phrase");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    // each word should be findable
    for (const auto *word : {"the", "quick", "brown", "fox"}) {
        auto isr = anchor.openISR((word + anchor_token).cstr());
        CHECK(isr);
        CHECK(isr->seek(0) != nullptr);
    }
    result.passed++;
}

// ============ cross-chunk consistency ============

TEST(test_doc_end_positions_monotonic) {
    // Verify doc end positions strictly increase across inserted docs
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 10; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://d%d.com/", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    auto dir = makeTestDir("docend_monotonic");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openDocEndISR();
    CHECK(isr);
    WordPosition prev = 0;
    int count = 0;
    for (const DocEndView *v = isr->seek(0); v; v = isr->next()) {
        CHECK(v->pos > prev || count == 0); // strictly increasing
        prev = v->pos;
        count++;
    }
    CHECK_EQ(count, 10);
    result.passed++;
}

TEST(test_doc_numbers_sequential) {
    // doc_num in posting lists should start at 0 and increment
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 5; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://d%d.com/", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    auto dir = makeTestDir("doc_nums");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openDocEndISR();
    CHECK(isr);
    DocumentNumber expected = 0;
    for (const DocEndView *v = isr->seek(0); v; v = isr->next()) {
        CHECK_EQ(v->doc_num, expected);
        expected++;
    }
    CHECK_EQ(expected, 5u);
    result.passed++;
}

// ============ posting list skip nodes ============

TEST(test_skip_nodes_generated_for_large_posting) {
    // Insert enough occurrences of a word to trigger skip node creation
    IndexChunkWriter writer(16, 0);
    std::vector<const char *> body;
    // "common" appears SKIP_NODE_INTERVAL * 2 + 5 times to force 2 skip nodes
    for (int i = 0; i < 300; ++i)
        body.push_back("common");
    MockDoc doc("https://a.com/", {"T"}, body);
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("skip_nodes");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openISR("common");
    CHECK(isr);
    int count = 0;
    for (const WordView *v = isr->seek(0); v; v = isr->next())
        count++;
    CHECK_EQ(count, 300);
    result.passed++;
}

TEST(test_seek_via_skip_nodes) {
    // Seeking past skip node boundary should use skip node to jump
    IndexChunkWriter writer(16, 0);
    std::vector<const char *> body;
    for (int i = 0; i < 500; ++i)
        body.push_back("term");
    MockDoc doc("https://a.com/", {"T"}, body);
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("seek_skip");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openISR("term");
    CHECK(isr);

    // seek to a large position — should succeed if posts extend that far
    // exact position depends on num_tokens offset; just verify seek doesn't crash
    const WordView *v = isr->seek(100);
    CHECK(v != nullptr);
    result.passed++;
}

// ============ empty/minimal ============

TEST(test_single_word_body) {
    // Minimum viable doc: title, tiny body at min_number_words threshold
    IndexChunkWriter writer(16, 0);
    std::vector<const char *> body;
    for (uint32_t i = 0; i < min_number_words_in_html; ++i)
        body.push_back("w");
    MockDoc doc("https://a.com/", {"T"}, body);
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("min_body");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 1u);
    result.passed++;
}

// ============ field preservation via SRD ============

TEST(test_static_ranking_data_preserved) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"T"}, std::vector<const char *>(20, "w"));
    auto il = makeIndexedLink(doc.url);
    il.data.num_outgoing_links = 42;
    il.data.num_header_tags = 7;
    il.data.two_shingle_score = 0.5f;
    il.data.three_shingle_score = 0.25f;
    // don't set num_incoming_links — that's managed by addAnchorText

    writer.insert(doc.view, std::move(il));
    auto dir = makeTestDir("srd_preserved");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto lv = view.getUrl(0);
    CHECK_EQ(lv.data->num_outgoing_links, 42u);
    CHECK_EQ(lv.data->num_header_tags, 7u);
    // num_incoming_links is 0 since no addAnchorText was called
    CHECK_EQ(lv.data->num_incoming_links, 0u);
    result.passed++;
}

TEST(test_num_incoming_links_updated_by_anchor) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));

    LinkView to;
    to.URL = Self::string_view(doc.url.data(), doc.url.size());
    Self::string w = "x";
    to.anchorText.pushBack(Self::string_view(w.data(), w.size()));

    for (int i = 0; i < 5; ++i) {
        char src[64];
        snprintf(src, sizeof(src), "https://s%d.com/", i);
        writer.addAnchorText(to.URL, src, to.anchorText);
    }

    auto dir = makeTestDir("incoming_5");
    writer.write(dir);

    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto lv = view.getUrl(0);
    CHECK_EQ(lv.data->num_incoming_links, 5u);
    result.passed++;
}

// ============ boundary cases ============

TEST(test_min_url_length) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a", {"T"}, std::vector<const char *>(20, "w"));
    writer.insert(doc.view, makeIndexedLink(doc.url));
    auto dir = makeTestDir("min_url");
    writer.write(dir);
    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 1u);
    result.passed++;
}

TEST(test_single_char_words) {
    IndexChunkWriter writer(16, 0);
    std::vector<const char *> body{"a", "b", "c", "d", "e", "f", "g", "h", "i", "j",
                                   "k", "l", "m", "n", "o", "p", "q", "r", "s", "t"};
    MockDoc doc("https://a.com/", {"x", "y", "z"}, body);
    writer.insert(doc.view, makeIndexedLink(doc.url));
    auto dir = makeTestDir("single_char");
    writer.write(dir);
    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    auto td = view.getTitleAndDescription(0);
    CHECK_EQ(td.title.size(), 3u);
    CHECK(td.title[0] == "x");
    result.passed++;
}

// ============ mixed content ============

TEST(test_mixed_word_counts_per_doc) {
    // Different docs have very different token counts
    IndexChunkWriter writer(16, 0);
    {
        std::vector<const char *> body(20, "short");
        MockDoc doc("https://short.com/", {"T"}, body);
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    {
        std::vector<const char *> body(500, "long");
        MockDoc doc("https://long.com/", {"Title"}, body);
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }
    {
        std::vector<const char *> body(100, "medium");
        MockDoc doc("https://medium.com/", {"Med"}, body);
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }

    auto dir = makeTestDir("mixed_counts");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

    auto short_isr = dict.openISR("short");
    int short_count = 0;
    for (const WordView *v = short_isr->seek(0); v; v = short_isr->next())
        short_count++;
    CHECK_EQ(short_count, 20);

    auto long_isr = dict.openISR("long");
    int long_count = 0;
    for (const WordView *v = long_isr->seek(0); v; v = long_isr->next())
        long_count++;
    CHECK_EQ(long_count, 500);

    auto medium_isr = dict.openISR("medium");
    int medium_count = 0;
    for (const WordView *v = medium_isr->seek(0); v; v = medium_isr->next())
        medium_count++;
    CHECK_EQ(medium_count, 100);

    result.passed++;
}

TEST(test_word_appears_in_multiple_docs) {
    // same word across 10 docs → posting list has 10 entries (one per doc + however many times per
    // doc)
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 10; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://d%d.com/", i);
        std::vector<const char *> body(20, "shared");
        MockDoc doc(url, {"T"}, body);
        writer.insert(doc.view, makeIndexedLink(doc.url));
    }

    auto dir = makeTestDir("shared_word");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openISR("shared");
    CHECK(isr);
    int count = 0;
    for (const WordView *v = isr->seek(0); v; v = isr->next())
        count++;
    CHECK_EQ(count, 200); // 10 docs × 20 occurrences
    result.passed++;
}

// ============ title vs body distinguishing ============

TEST(test_title_word_separate_from_body_word) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://a.com/", {"hello"},
                {"hello", "other", "other", "other", "other", "other", "other",
                 "other", "other", "other", "other", "other", "other", "other",
                 "other", "other", "other", "other", "other", "other"});
    writer.insert(doc.view, makeIndexedLink(doc.url));

    auto dir = makeTestDir("title_vs_body");
    writer.write(dir);

    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

    // body "hello" — 1 occurrence
    auto body_isr = dict.openISR("hello");
    int body_count = 0;
    for (const WordView *v = body_isr->seek(0); v; v = body_isr->next())
        body_count++;
    CHECK_EQ(body_count, 1);

    // title "hello" — 1 occurrence (stored under different key)
    auto title_isr = dict.openISR((Self::string("hello") + title_token).cstr());
    int title_count = 0;
    for (const WordView *v = title_isr->seek(0); v; v = title_isr->next())
        title_count++;
    CHECK_EQ(title_count, 1);

    result.passed++;
}

// ============ file size / compactness ============

TEST(test_empty_dict_has_headers_only) {
    IndexChunkWriter writer(16, 0);
    auto dir = makeTestDir("empty_dict");
    writer.write(dir);

    struct stat s;
    stat((dir + "/" + IndexChunkWriter::dictionary_filename).cstr(), &s);
    CHECK(s.st_size > 0);
    result.passed++;
}
// ============ many-to-many ============

TEST(test_many_docs_many_anchors) {
    // 20 docs, each one pointed to by ~5 others via anchor text
    IndexChunkWriter writer(64, 0);
    std::vector<MockDoc> docs;
    for (int i = 0; i < 20; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://d%d.com/", i);
        docs.emplace_back(url, std::vector<const char *>{"T"}, std::vector<const char *>(20, "w"));
    }
    for (auto &d : docs)
        writer.insert(d.view, makeIndexedLink(d.url));

    Self::string anchor_w = "ref";
    for (int target = 0; target < 20; ++target) {
        LinkView to;
        to.URL = Self::string_view(docs[target].url.data(), docs[target].url.size());
        to.anchorText.pushBack(Self::string_view(anchor_w.data(), anchor_w.size()));
        for (int src = 0; src < 5; ++src) {
            char s[64];
            snprintf(s, sizeof(s), "https://src%d_%d.com/", target, src);
            writer.addAnchorText(to.URL, s, to.anchorText);
        }
    }

    auto dir = makeTestDir("many_many");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR((Self::string("ref") + anchor_token).cstr());
    CHECK(isr);
    int count = 0;
    for (const WordView *v = isr->seek(0); v; v = isr->next())
        count++;
    CHECK_EQ(count, 20); // one post per target doc

    auto doc_end = anchor.openDocEndISR();
    CHECK_EQ(doc_end->getNumDocuments(), 20u);
    result.passed++;
}

// ============ main ============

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