#include "index_types.h"
#include "index_views.h"
#include "indexer.h"
#include "safe_parser.h"
#include "types.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sys/stat.h>
#include <vector>

namespace fs = std::filesystem;

struct MockDoc {
    Self::string url;
    Self::vector<Self::string> title_words;
    Self::vector<Self::string> body_words;
    Self::vector<Self::string> desc_words;
    std::vector<char> link_buffer; // backing storage for view.data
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

        for (const auto &t : title_words)
            view.titleWords.pushBack(Self::string_view(t.data(), t.size()));
        for (const auto &b : body_words)
            view.words.pushBack(Self::string_view(b.data(), b.size()));
        for (const auto &d : desc_words)
            view.description.pushBack(Self::string_view(d.data(), d.size()));

        // Build the StoredLink and serialize into link_buffer
        StoredLink stored{PostCrawlData{1, false, false}, url};
        link_buffer.resize(stored.encodingSize() + 8); // some padding
        uint8_t written = stored.write(link_buffer.data(), link_buffer.data() + link_buffer.size());
        assert(written > 0);

        // Construct StoredLinkView pointing into link_buffer
        view.data = StoredLinkView(link_buffer.data(), link_buffer.data() + link_buffer.size());

        view.html_len = 1000;
        view.gzip_size = 400;
        view.num_header_tags = 2;
        view.min_shingles_hash = 0;
    }

    // No copy — we have a moved-only view inside.
    MockDoc(const MockDoc &) = delete;
    MockDoc &operator=(const MockDoc &) = delete;
    MockDoc(MockDoc &&) = default;
    MockDoc &operator=(MockDoc &&) = default;
};

static SafeParser makeParser(const ParsedHTMLDataView &view, uint32_t min_words = 0) {
    return SafeParser(view, min_words);
}

// ============ test harness (same as before) ============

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

// ============ helpers ============

static const Self::string anchor_token = Self::string(1, static_cast<char>(TokenType::AnchorText));
static const Self::string title_token = Self::string(1, static_cast<char>(TokenType::Title));

Self::string makeTestDir(const char *name) {
    Self::string dir = "/tmp/idxviews_test_";
    dir += name;
    fs::remove_all(dir.cstr());
    fs::create_directories(dir.cstr());
    return dir;
}

Self::string buildTestChunk(const char *name, int num_docs = 3) {
    IndexChunkWriter writer(32, 0);
    for (int i = 0; i < num_docs; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://doc%d.com/page", i);
        std::vector<const char *> body(20, "bodyword");
        MockDoc doc(url, {"title"}, body);
        SafeParser parser(doc.view, 0);
        if (!parser.valid)
            continue;
        writer.insert(std::move(parser));
    }
    auto dir = makeTestDir(name);
    writer.write(dir);
    return dir;
}

// ============ LinksView tests ============

TEST(test_linksview_basic) {
    auto dir = buildTestChunk("linksview_basic", 3);
    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    CHECK_EQ(view.getNumUrls(), 3u);
    result.passed++;
}

TEST(test_linksview_all_urls_retrievable) {
    auto dir = buildTestChunk("linksview_all", 5);
    LinksView view(dir + "/" + IndexChunkWriter::links_filename);
    for (uint32_t i = 0; i < view.getNumUrls(); ++i) {
        auto lv = view.getUrl(i);
        auto td = view.getTitleAndDescription(i);
        CHECK_EQ(td.title.size(), 1u);
        CHECK(td.title[0] == "title");
    }
    result.passed++;
}

TEST(test_linksview_missing_file_throws) {
    bool threw = false;
    try {
        LinksView view("/tmp/nonexistent/links.dat");
    } catch (const std::runtime_error &) {
        threw = true;
    }
    CHECK(threw);
    result.passed++;
}

TEST(test_linksview_bad_magic_throws) {
    auto dir = buildTestChunk("linksview_bad_magic", 1);
    auto path = dir + "/" + IndexChunkWriter::links_filename;
    FILE *f = fopen(path.cstr(), "r+b");
    uint32_t bad = 0x0;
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

// ============ DictionaryView tests ============

TEST(test_dictview_basic) {
    auto dir = buildTestChunk("dictview_basic", 2);
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

    auto isr = dict.openISR("bodyword");
    CHECK(isr);
    int count = 0;
    for (const WordView *v = isr->seek(0); v; v = isr->next())
        count++;
    CHECK_EQ(count, 40); // 2 docs × 20 occurrences
    result.passed++;
}

TEST(test_dictview_absent_token) {
    auto dir = buildTestChunk("dictview_absent", 2);
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto isr = dict.openISR("nonexistent_word");
    CHECK(!isr || !isr->seek(0));
    result.passed++;
}

TEST(test_dictview_doc_end_isr_count) {
    auto dir = buildTestChunk("dictview_docend", 7);
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    auto doc_end = dict.openDocEndISR();
    CHECK(doc_end);
    CHECK_EQ(doc_end->getNumDocuments(), 7u);
    result.passed++;
}

TEST(test_dictview_num_tokens) {
    auto dir = buildTestChunk("dictview_numtok", 3);
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    // 3 docs × (1 title word + 20 body words + 1 doc_end) = 66
    CHECK(dict.getNumTokens() >= 60);
    result.passed++;
}

TEST(test_dictview_unique_tokens) {
    auto dir = buildTestChunk("dictview_uniq", 3);
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
    // "title" (w/ title_token) and "bodyword" = 2 unique tokens
    CHECK_EQ(dict.getNumUniqueTokens(), 2u);
    result.passed++;
}

TEST(test_dictview_title_suffix_distinct) {
    auto dir = buildTestChunk("dictview_title_dist", 1);
    DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

    // "title" as body word — should be absent (only in title position)
    auto body_isr = dict.openISR("title");
    CHECK(!body_isr || !body_isr->seek(0));

    // "title" + title_token — should exist
    auto title_isr = dict.openISR((Self::string("title") + title_token).cstr());
    CHECK(title_isr);
    CHECK(title_isr->seek(0) != nullptr);
    result.passed++;
}

// ============ AnchorView tests ============

TEST(test_anchorview_basic) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    SafeParser parser(doc.view, 0);
    CHECK(parser.valid);
    writer.insert(std::move(parser));

    Self::vector<Self::string> anchor_text;
    anchor_text.pushBack(Self::string("anchor"));
    writer.addAnchorText(Self::string("https://target.com/"), Self::string("https://src.com/"),
                         anchor_text);

    auto dir = makeTestDir("anchorview_basic");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR((Self::string("anchor") + anchor_token).cstr());
    CHECK(isr);
    CHECK(isr->seek(0) != nullptr);
    result.passed++;
}

TEST(test_anchorview_doc_end_isr) {
    IndexChunkWriter writer(16, 0);
    for (int i = 0; i < 4; ++i) {
        char url[64];
        snprintf(url, sizeof(url), "https://d%d.com/", i);
        MockDoc doc(url, {"T"}, std::vector<const char *>(20, "w"));
        SafeParser parser(doc.view, 0);
        CHECK(parser.valid);
        writer.insert(std::move(parser));
    }
    auto dir = makeTestDir("anchorview_docend");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto doc_end = anchor.openDocEndISR();
    CHECK(doc_end);
    CHECK_EQ(doc_end->getNumDocuments(), 4u);
    result.passed++;
}

TEST(test_anchorview_isr_returns_anchor_type) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://target.com/", {"T"}, std::vector<const char *>(20, "w"));
    SafeParser parser(doc.view, 0);
    CHECK(parser.valid);
    writer.insert(std::move(parser));

    Self::vector<Self::string> anchor_text;
    anchor_text.pushBack(Self::string("check"));

    for (int i = 0; i < 4; ++i) {
        char src[64];
        snprintf(src, sizeof(src), "https://s%d.com/", i);
        writer.addAnchorText(Self::string("https://target.com/"), Self::string(src), anchor_text);
    }

    auto dir = makeTestDir("anchorview_type");
    writer.write(dir);

    AnchorView anchor(dir + "/" + IndexChunkWriter::anchor_filename);
    auto isr = anchor.openISR((Self::string("check") + anchor_token).cstr());
    CHECK(isr);
    const WordView *v = isr->seek(0);
    CHECK(v);
    const auto *av = dynamic_cast<const AnchorWordView *>(v);
    CHECK(av != nullptr);
    CHECK_EQ(av->getLogCount(), 2u); // log2(4) = 2
    result.passed++;
}

// ============ IndexChunkView tests ============

TEST(test_chunkview_construction) {
    auto dir = buildTestChunk("chunkview_ctor", 3);
    IndexChunkView chunk(dir);

    CHECK_EQ(chunk.getLinksView().getNumUrls(), 3u);
    auto doc_end = chunk.getDictionaryView().openDocEndISR();
    CHECK(doc_end);
    CHECK_EQ(doc_end->getNumDocuments(), 3u);
    result.passed++;
}

TEST(test_chunkview_all_views_accessible) {
    auto dir = buildTestChunk("chunkview_views", 2);
    IndexChunkView chunk(dir);

    const auto &links = chunk.getLinksView();
    const auto &dict = chunk.getDictionaryView();
    const auto &anchor = chunk.getAnchorView();

    CHECK_EQ(links.getNumUrls(), 2u);
    CHECK(dict.openISR("bodyword") != nullptr);
    (void)anchor; // just verify it's accessible, no content
    result.passed++;
}

TEST(test_chunkview_move_semantics) {
    auto dir = buildTestChunk("chunkview_move", 2);
    IndexChunkView chunk1(dir);
    uint32_t n1 = chunk1.getLinksView().getNumUrls();

    IndexChunkView chunk2 = std::move(chunk1);
    CHECK_EQ(chunk2.getLinksView().getNumUrls(), n1);
    result.passed++;
}

TEST(test_chunkview_missing_dir_throws) {
    bool threw = false;
    try {
        IndexChunkView chunk("/tmp/this_dir_does_not_exist_idxview");
    } catch (const std::runtime_error &) {
        threw = true;
    }
    CHECK(threw);
    result.passed++;
}

// ============ polymorphism via base class ============

TEST(test_dict_wrapper_polymorphism) {
    auto dir = buildTestChunk("poly_dict", 1);
    DictionaryView concrete(dir + "/" + IndexChunkWriter::dictionary_filename);

    // Access through base class interface
    const DictionaryViewWrapper *wrapper = &concrete;
    auto isr = wrapper->openISR("bodyword");
    CHECK(isr);
    CHECK(isr->seek(0) != nullptr);

    auto doc_end = wrapper->openDocEndISR();
    CHECK(doc_end);
    CHECK_EQ(doc_end->getNumDocuments(), 1u);
    result.passed++;
}

TEST(test_anchor_wrapper_polymorphism) {
    IndexChunkWriter writer(16, 0);
    MockDoc doc("https://x.com/", {"hello"}, std::vector<const char *>(20, "bodyword"));
    SafeParser parser(doc.view, 0);
    CHECK(parser.valid);
    writer.insert(std::move(parser));

    Self::vector<Self::string> anchor_text;
    anchor_text.pushBack(Self::string("z"));
    writer.addAnchorText(Self::string("https://x.com/"), Self::string("https://s.com/"),
                         anchor_text);

    auto dir = makeTestDir("poly_anchor");
    writer.write(dir);

    AnchorView concrete(dir + "/" + IndexChunkWriter::anchor_filename);
    const DictionaryViewWrapper *wrapper = &concrete;
    auto isr = wrapper->openISR((Self::string("z") + anchor_token).cstr());
    CHECK(isr);
    CHECK(isr->seek(0) != nullptr);
    result.passed++;
}

// ============ file handle / mmap lifetime ============

TEST(test_linksview_destruction_safe) {
    // LinksView uses mmap; verify destructor doesn't crash
    auto dir = buildTestChunk("view_dtor", 5);
    {
        LinksView view(dir + "/" + IndexChunkWriter::links_filename);
        CHECK_EQ(view.getNumUrls(), 5u);
    } // destructor called, should not crash or leak
    result.passed++;
}

TEST(test_multiple_views_same_file) {
    // Open multiple LinksView instances against the same file
    auto dir = buildTestChunk("multi_view", 3);
    auto path = dir + "/" + IndexChunkWriter::links_filename;

    LinksView v1(path);
    LinksView v2(path);
    CHECK_EQ(v1.getNumUrls(), 3u);
    CHECK_EQ(v2.getNumUrls(), 3u);

    // both should return same data
    auto td1 = v1.getTitleAndDescription(0);
    auto td2 = v2.getTitleAndDescription(0);
    CHECK_EQ(td1.title.size(), td2.title.size());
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