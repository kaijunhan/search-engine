#include "index_types.h"
#include "leaf_ISR.h" // or wherever your ISR header lives
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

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
        auto _a = (a);                                                                             \
        auto _b = (b);                                                                             \
        if (!(_a == _b)) {                                                                         \
            std::cerr << "    FAIL: " << #a << " == " << #b << " at line " << __LINE__ << " (got " \
                      << _a << " vs " << _b << ")\n";                                              \
            result.failed++;                                                                       \
            return;                                                                                \
        }                                                                                          \
    } while (0)

// ============ helpers ============

// Build a serialized PostingList from absolute positions.
// Returns owned buffer.
static std::vector<uint8_t>
buildPostingList(const std::vector<std::pair<WordPosition, DocumentNumber>> &entries) {
    PostingList pl;
    for (auto &[pos, doc] : entries)
        pl.insertPost(pos, doc);
    std::vector<uint8_t> buf(pl.bytesRequired());
    pl.write(reinterpret_cast<char *>(buf.data()),
             reinterpret_cast<char *>(buf.data() + buf.size()));
    return buf;
}

static std::vector<uint8_t>
buildDocEndPostingList(const std::vector<std::pair<WordPosition, DocumentNumber>> &entries) {
    DocEndPostingList pl;
    for (auto &[pos, doc] : entries)
        pl.insertDocEnd(pos, doc);
    std::vector<uint8_t> buf(pl.bytesRequired());
    pl.write(reinterpret_cast<char *>(buf.data()),
             reinterpret_cast<char *>(buf.data() + buf.size()));
    return buf;
}

// ============ findSkipNode ============

TEST(test_findSkipNode_empty) {
    CHECK(findSkipNode<Index::SkipNode>(nullptr, 0, 5) == nullptr);
    result.passed++;
}

TEST(test_findSkipNode_before_first) {
    Index::SkipNode nodes[] = {{10, 0}, {50, 100}, {100, 200}};
    CHECK(findSkipNode(nodes, 3, 5) == nullptr);
    result.passed++;
}

TEST(test_findSkipNode_exact_match) {
    Index::SkipNode nodes[] = {{10, 0}, {50, 100}, {100, 200}};
    auto *r = findSkipNode(nodes, 3, 50);
    CHECK(r != nullptr);
    CHECK_EQ(r->word_location, 50u);
    result.passed++;
}

TEST(test_findSkipNode_between) {
    Index::SkipNode nodes[] = {{10, 0}, {50, 100}, {100, 200}};
    auto *r = findSkipNode(nodes, 3, 75);
    CHECK(r != nullptr);
    CHECK_EQ(r->word_location, 50u);
    result.passed++;
}

TEST(test_findSkipNode_past_last) {
    Index::SkipNode nodes[] = {{10, 0}, {50, 100}, {100, 200}};
    auto *r = findSkipNode(nodes, 3, 1000);
    CHECK(r != nullptr);
    CHECK_EQ(r->word_location, 100u);
    result.passed++;
}

// ============ RegularWordISR basic ============

TEST(test_word_isr_basic_iteration) {
    auto buf = buildPostingList({{5, 0}, {10, 0}, {15, 1}, {20, 1}});
    RegularWordISR isr(buf.data());

    auto *v = isr.seek(0);
    CHECK(v);
    CHECK_EQ(v->pos, 5u);

    v = isr.next();
    CHECK(v);
    CHECK_EQ(v->pos, 10u);
    v = isr.next();
    CHECK(v);
    CHECK_EQ(v->pos, 15u);
    v = isr.next();
    CHECK(v);
    CHECK_EQ(v->pos, 20u);
    v = isr.next();
    CHECK(v == nullptr);
    result.passed++;
}

TEST(test_word_isr_seek_exact) {
    auto buf = buildPostingList({{5, 0}, {10, 0}, {15, 1}, {20, 1}});
    RegularWordISR isr(buf.data());
    auto *v = isr.seek(15);
    CHECK(v);
    CHECK_EQ(v->pos, 15u);
    result.passed++;
}

TEST(test_word_isr_seek_between) {
    auto buf = buildPostingList({{5, 0}, {10, 0}, {15, 1}, {20, 1}});
    RegularWordISR isr(buf.data());
    auto *v = isr.seek(7);
    CHECK(v);
    CHECK_EQ(v->pos, 10u);
    result.passed++;
}

TEST(test_word_isr_seek_past_end) {
    auto buf = buildPostingList({{5, 0}, {10, 0}});
    RegularWordISR isr(buf.data());
    auto *v = isr.seek(100);
    CHECK(v == nullptr);
    result.passed++;
}

TEST(test_word_isr_seek_zero) {
    auto buf = buildPostingList({{5, 0}, {10, 0}});
    RegularWordISR isr(buf.data());
    auto *v = isr.seek(0);
    CHECK(v);
    CHECK_EQ(v->pos, 5u);
    result.passed++;
}

TEST(test_word_isr_seek_resets_when_past) {
    auto buf = buildPostingList({{5, 0}, {10, 0}, {15, 1}});
    RegularWordISR isr(buf.data());
    isr.seek(15);          // advance to last
    auto *v = isr.seek(5); // seek backward — should reset
    CHECK(v);
    CHECK_EQ(v->pos, 5u);
    result.passed++;
}

// ============ skip nodes ============

TEST(test_word_isr_seek_uses_skip_nodes) {
    // SKIP_NODE_INTERVAL = 128, so 300 posts gives ~2 skip nodes.
    std::vector<std::pair<WordPosition, DocumentNumber>> entries;
    for (uint32_t i = 1; i <= 300; ++i)
        entries.emplace_back(i, 0);
    auto buf = buildPostingList(entries);
    RegularWordISR isr(buf.data());

    // jump to position 250 — should land exactly on it
    auto *v = isr.seek(250);
    CHECK(v);
    CHECK_EQ(v->pos, 250u);

    v = isr.next();
    CHECK(v);
    CHECK_EQ(v->pos, 251u);
    result.passed++;
}

TEST(test_word_isr_iterate_all_300) {
    std::vector<std::pair<WordPosition, DocumentNumber>> entries;
    for (uint32_t i = 1; i <= 300; ++i)
        entries.emplace_back(i, 0);
    auto buf = buildPostingList(entries);
    RegularWordISR isr(buf.data());

    int count = 0;
    for (auto *v = isr.seek(0); v; v = isr.next())
        ++count;
    CHECK_EQ(count, 300);
    result.passed++;
}

// ============ nearest ============

TEST(test_word_isr_nearest_left_closer) {
    auto buf = buildPostingList({{5, 0}, {15, 1}});
    RegularWordISR isr(buf.data());
    auto *v = isr.nearest(8); // |8-5|=3, |15-8|=7 → 5 closer
    CHECK(v);
    CHECK_EQ(v->pos, 5u);
    result.passed++;
}

TEST(test_word_isr_nearest_right_closer) {
    auto buf = buildPostingList({{5, 0}, {15, 1}});
    RegularWordISR isr(buf.data());
    auto *v = isr.nearest(12); // |12-5|=7, |15-12|=3 → 15 closer
    CHECK(v);
    CHECK_EQ(v->pos, 15u);
    result.passed++;
}

TEST(test_word_isr_nearest_tie) {
    auto buf = buildPostingList({{5, 0}, {15, 1}});
    RegularWordISR isr(buf.data());
    auto *v = isr.nearest(10); // tie — code picks left per `<=`
    CHECK(v);
    CHECK_EQ(v->pos, 5u);
    result.passed++;
}

// ============ DocEndISR ============

TEST(test_doc_end_isr_basic) {
    auto buf = buildDocEndPostingList({{100, 0}, {200, 1}, {300, 2}});
    RegularDocEndISR isr(buf.data(), buf.size());

    auto *v = isr.seek(0);
    CHECK(v);
    CHECK_EQ(v->pos, 100u);
    CHECK_EQ(v->doc_num, 0u);

    v = isr.next();
    CHECK(v);
    CHECK_EQ(v->pos, 200u);
    CHECK_EQ(v->doc_num, 1u);

    v = isr.next();
    CHECK(v);
    CHECK_EQ(v->pos, 300u);
    CHECK_EQ(v->doc_num, 2u);
    result.passed++;
}

TEST(test_doc_end_isr_seek_lands_in_correct_doc) {
    auto buf = buildDocEndPostingList({{100, 0}, {200, 1}, {300, 2}});
    RegularDocEndISR isr(buf.data(), buf.size());

    auto *v = isr.seek(150); // 150 is in doc 1 (101..200)
    CHECK(v);
    CHECK_EQ(v->doc_num, 1u);
    CHECK_EQ(isr.getDocumentStart(), 101u);
    CHECK_EQ(isr.getCurrentDocumentLength(), 99u); // 200 - 100 - 1
    result.passed++;
}

TEST(test_doc_end_isr_first_doc_special) {
    auto buf = buildDocEndPostingList({{100, 0}, {200, 1}});
    RegularDocEndISR isr(buf.data(), buf.size());

    auto *v = isr.seek(50); // in doc 0
    CHECK(v);
    CHECK_EQ(v->doc_num, 0u);
    CHECK_EQ(isr.getDocumentStart(), 100u);
    CHECK_EQ(isr.getCurrentDocumentLength(), 100u); // doc 0 special: returns pos
    result.passed++;
}

TEST(test_doc_end_isr_num_documents) {
    auto buf = buildDocEndPostingList({{100, 0}, {200, 1}, {300, 2}, {400, 3}, {500, 4}});
    RegularDocEndISR isr(buf.data(), buf.size());
    CHECK_EQ(isr.getNumDocuments(), 5u);
    result.passed++;
}

TEST(test_multi_posting_lists_with_many_docs) {
    // Setup: 100 docs, each ~50 body words.
    // 3 target words inserted with controlled distributions across docs:
    //   "alpha"   -> appears in every doc, 1x per doc                    (100 posts)
    //   "beta"    -> appears in even-numbered docs only, 2x per doc      (100 posts)
    //   "gamma"   -> appears in docs where (doc_num % 5 == 0), 3x per doc (60 posts)
    //
    // Each doc has structure: filler words + interleaved targets + filler.
    // After insertion, verify:
    //   - each posting list has the right total count
    //   - every post position falls within the boundary of the doc it should be in
    //   - no target post lands in the wrong doc

    constexpr int N_DOCS = 100;
    constexpr int FILLER_PER_DOC = 50;

    PostingList alpha_pl, beta_pl, gamma_pl;
    DocEndPostingList doc_ends_pl;

    // Track expected: which docs each word appears in
    std::vector<DocumentNumber> alpha_docs;
    std::vector<DocumentNumber> beta_docs;
    std::vector<DocumentNumber> gamma_docs;

    WordPosition pos = 0;

    for (int doc = 0; doc < N_DOCS; ++doc) {
        // Insert filler words first (just advance pos to simulate them)
        // Half the filler before targets, half after, with target words mixed in.

        // First half of filler
        for (int i = 0; i < FILLER_PER_DOC / 2; ++i) {
            ++pos;
        }

        // alpha: every doc, 1x
        alpha_pl.insertPost(pos, doc);
        alpha_docs.push_back(doc);
        ++pos;

        // beta: even docs, 2x
        if (doc % 2 == 0) {
            beta_pl.insertPost(pos, doc);
            beta_docs.push_back(doc);
            ++pos;
            beta_pl.insertPost(pos, doc);
            beta_docs.push_back(doc);
            ++pos;
        }

        // gamma: docs divisible by 5, 3x
        if (doc % 5 == 0) {
            for (int g = 0; g < 3; ++g) {
                gamma_pl.insertPost(pos, doc);
                gamma_docs.push_back(doc);
                ++pos;
            }
        }

        // Second half of filler
        for (int i = 0; i < FILLER_PER_DOC / 2; ++i) {
            ++pos;
        }

        // Doc end token
        doc_ends_pl.insertDocEnd(pos, doc);
        ++pos;
    }

    // Serialize all posting lists
    auto serialize = [](auto &pl) {
        std::vector<uint8_t> buf(pl.bytesRequired());
        pl.write(reinterpret_cast<char *>(buf.data()),
                 reinterpret_cast<char *>(buf.data() + buf.size()));
        return buf;
    };

    auto alpha_buf = serialize(alpha_pl);
    auto beta_buf = serialize(beta_pl);
    auto gamma_buf = serialize(gamma_pl);
    auto docend_buf = serialize(doc_ends_pl);

    // Build expected doc boundary table from the source positions
    // (we reconstruct from doc_ends_pl directly to mirror what the index sees)
    RegularDocEndISR doc_end_isr(docend_buf.data(), docend_buf.size());
    std::vector<WordPosition> doc_end_positions;
    for (auto *v = doc_end_isr.seek(0); v; v = doc_end_isr.next()) {
        doc_end_positions.push_back(v->pos);
    }
    CHECK_EQ(doc_end_positions.size(), static_cast<size_t>(N_DOCS));

    // Helper: given a position, return the doc it belongs to
    auto doc_of_pos = [&](WordPosition p) -> DocumentNumber {
        for (size_t i = 0; i < doc_end_positions.size(); ++i) {
            if (p <= doc_end_positions[i])
                return static_cast<DocumentNumber>(i);
        }
        return static_cast<DocumentNumber>(-1);
    };

    // ---- verify alpha ----
    {
        RegularWordISR isr(alpha_buf.data());
        size_t i = 0;
        for (auto *v = isr.seek(0); v; v = isr.next(), ++i) {
            CHECK(i < alpha_docs.size());
            DocumentNumber actual_doc = doc_of_pos(v->pos);
            if (actual_doc != alpha_docs[i]) {
                std::cerr << "alpha post " << i << " at pos=" << v->pos << " landed in doc "
                          << actual_doc << " but expected doc " << alpha_docs[i] << "\n";
            }
            CHECK_EQ(actual_doc, alpha_docs[i]);
        }
        CHECK_EQ(i, alpha_docs.size());
    }

    // ---- verify beta ----
    {
        RegularWordISR isr(beta_buf.data());
        size_t i = 0;
        for (auto *v = isr.seek(0); v; v = isr.next(), ++i) {
            CHECK(i < beta_docs.size());
            DocumentNumber actual_doc = doc_of_pos(v->pos);
            if (actual_doc != beta_docs[i]) {
                std::cerr << "beta post " << i << " at pos=" << v->pos << " landed in doc "
                          << actual_doc << " but expected doc " << beta_docs[i] << "\n";
            }
            CHECK_EQ(actual_doc, beta_docs[i]);
        }
        CHECK_EQ(i, beta_docs.size());
    }

    // ---- verify gamma ----
    {
        RegularWordISR isr(gamma_buf.data());
        size_t i = 0;
        for (auto *v = isr.seek(0); v; v = isr.next(), ++i) {
            CHECK(i < gamma_docs.size());
            DocumentNumber actual_doc = doc_of_pos(v->pos);
            if (actual_doc != gamma_docs[i]) {
                std::cerr << "gamma post " << i << " at pos=" << v->pos << " landed in doc "
                          << actual_doc << " but expected doc " << gamma_docs[i] << "\n";
            }
            CHECK_EQ(actual_doc, gamma_docs[i]);
        }
        CHECK_EQ(i, gamma_docs.size());
    }

    // ---- count assertions ----
    {
        RegularWordISR alpha_isr(alpha_buf.data());
        int c = 0;
        for (auto *v = alpha_isr.seek(0); v; v = alpha_isr.next())
            ++c;
        CHECK_EQ(c, N_DOCS); // 100
    }
    {
        RegularWordISR beta_isr(beta_buf.data());
        int c = 0;
        for (auto *v = beta_isr.seek(0); v; v = beta_isr.next())
            ++c;
        CHECK_EQ(c, N_DOCS); // 50 docs * 2 = 100
    }
    {
        RegularWordISR gamma_isr(gamma_buf.data());
        int c = 0;
        for (auto *v = gamma_isr.seek(0); v; v = gamma_isr.next())
            ++c;
        CHECK_EQ(c, (N_DOCS / 5) * 3); // 20 docs * 3 = 60
    }

    // ---- random seeks should land in the correct doc ----
    {
        RegularWordISR alpha_isr(alpha_buf.data());
        // Seek to mid-doc 42 — alpha at that doc should be findable
        WordPosition doc42_start = (42 == 0) ? 0 : doc_end_positions[41];
        WordPosition doc42_end = doc_end_positions[42];
        auto *v = alpha_isr.seek(doc42_start + 1);
        CHECK(v);
        // The first alpha at or after doc42_start+1 should be inside doc 42 or later
        DocumentNumber d = doc_of_pos(v->pos);
        CHECK(d >= 42);
        if (d == 42) {
            CHECK(v->pos > doc42_start && v->pos <= doc42_end);
        }
    }

    result.passed++;
}

TEST(test_doc_end_isr_navigation_with_many_docs) {
    constexpr int N_DOCS = 200;

    DocEndPostingList doc_ends_pl;

    std::vector<WordPosition> expected_doc_ends;
    std::vector<uint32_t> expected_doc_lengths;
    std::vector<WordPosition> expected_doc_starts;

    WordPosition pos = 0;
    for (int doc = 0; doc < N_DOCS; ++doc) {
        uint32_t doc_length = 50 + (doc % 30);
        if (doc == 0) {
            pos = doc_length;
            expected_doc_starts.push_back(0);
        } else {
            pos = expected_doc_ends.back() + doc_length + 1;
            expected_doc_starts.push_back(expected_doc_ends.back() + 1);
        }
        doc_ends_pl.insertDocEnd(pos, doc);
        expected_doc_ends.push_back(pos);
        expected_doc_lengths.push_back(doc_length);
    }

    std::vector<uint8_t> buf(doc_ends_pl.bytesRequired());
    doc_ends_pl.write(reinterpret_cast<char *>(buf.data()),
                      reinterpret_cast<char *>(buf.data() + buf.size()));

    // ---- forward iteration ----
    {
        RegularDocEndISR isr(buf.data(), buf.size());
        int i = 0;
        for (auto *v = isr.seek(0); v; v = isr.next(), ++i) {
            CHECK(i < N_DOCS);
            CHECK_EQ(v->pos, expected_doc_ends[i]);
            CHECK_EQ(v->doc_num, static_cast<DocumentNumber>(i));
        }
        CHECK_EQ(i, N_DOCS);
    }

    // ---- getNumDocuments ----
    {
        RegularDocEndISR isr(buf.data(), buf.size());
        CHECK_EQ(isr.getNumDocuments(), static_cast<uint32_t>(N_DOCS));
    }

    // ---- mid-doc seeks ----
    {
        RegularDocEndISR isr(buf.data(), buf.size());

        for (int target_doc : {0, 1, 7, 50, 99, 150, 199}) {
            WordPosition probe =
                (expected_doc_starts[target_doc] + expected_doc_ends[target_doc]) / 2;

            auto *v = isr.seek(probe);
            CHECK(v);
            if (v->doc_num != static_cast<DocumentNumber>(target_doc)) {
                std::cerr << "seek(" << probe << ") expected doc " << target_doc << " got doc "
                          << v->doc_num << "\n";
            }
            CHECK_EQ(v->doc_num, static_cast<DocumentNumber>(target_doc));
            CHECK_EQ(v->pos, expected_doc_ends[target_doc]);

            CHECK_EQ(isr.getDocumentNumber(), static_cast<DocumentNumber>(target_doc));
            if (target_doc == 0) {
                CHECK_EQ(isr.getDocumentStart(), expected_doc_ends[0]);
                CHECK_EQ(isr.getCurrentDocumentLength(), expected_doc_lengths[0]);
            } else {
                CHECK_EQ(isr.getDocumentStart(), expected_doc_starts[target_doc]);
                CHECK_EQ(isr.getCurrentDocumentLength(), expected_doc_lengths[target_doc]);
            }
        }
    }

    // ---- boundary seeks ----
    {
        RegularDocEndISR isr(buf.data(), buf.size());
        // exact end position of doc 50 → still doc 50 (the end token IS doc 50)
        auto *v = isr.seek(expected_doc_ends[50]);
        CHECK(v);
        CHECK_EQ(v->doc_num, 50u);

        // one past doc 50's end token → first body word of doc 51
        v = isr.seek(expected_doc_ends[50] + 1);
        CHECK(v);
        CHECK_EQ(v->doc_num, 51u);
    }

    // ---- seek past end ----
    {
        RegularDocEndISR isr(buf.data(), buf.size());
        auto *v = isr.seek(expected_doc_ends.back() + 1000);
        CHECK(v == nullptr);
    }

    // ---- backward seek (resets) ----
    {
        RegularDocEndISR isr(buf.data(), buf.size());
        isr.seek(expected_doc_ends[100]);
        auto *v = isr.seek(expected_doc_ends[5]);
        CHECK(v);
        CHECK_EQ(v->doc_num, 5u);
    }

    result.passed++;
}

TEST(test_doc_end_isr_single_doc_edge) {
    DocEndPostingList pl;
    pl.insertDocEnd(42, 0);

    std::vector<uint8_t> buf(pl.bytesRequired());
    pl.write(reinterpret_cast<char *>(buf.data()),
             reinterpret_cast<char *>(buf.data() + buf.size()));

    RegularDocEndISR isr(buf.data(), buf.size());
    CHECK_EQ(isr.getNumDocuments(), 1u);

    auto *v = isr.seek(0);
    CHECK(v);
    CHECK_EQ(v->doc_num, 0u);
    CHECK_EQ(v->pos, 42u);

    CHECK_EQ(isr.getDocumentStart(), 42u);
    CHECK_EQ(isr.getCurrentDocumentLength(), 42u);

    v = isr.next();
    CHECK(v == nullptr);
    result.passed++;
}

TEST(test_doc_end_isr_uniform_lengths) {
    constexpr int N_DOCS = 500;
    constexpr uint32_t DOC_LEN = 100;

    DocEndPostingList pl;
    WordPosition pos = 0;
    for (int doc = 0; doc < N_DOCS; ++doc) {
        if (doc == 0) {
            pos = DOC_LEN;
        } else {
            pos += DOC_LEN + 1;
        }
        pl.insertDocEnd(pos, doc);
    }

    std::vector<uint8_t> buf(pl.bytesRequired());
    pl.write(reinterpret_cast<char *>(buf.data()),
             reinterpret_cast<char *>(buf.data() + buf.size()));

    RegularDocEndISR isr(buf.data(), buf.size());
    CHECK_EQ(isr.getNumDocuments(), static_cast<uint32_t>(N_DOCS));

    int count = 0;
    for (auto *v = isr.seek(0); v; v = isr.next())
        ++count;
    CHECK_EQ(count, N_DOCS);

    {
        RegularDocEndISR isr2(buf.data(), buf.size());
        // doc 400's end position
        WordPosition target_end = DOC_LEN + 400 * (DOC_LEN + 1);
        WordPosition target_start = target_end - DOC_LEN + 1; // first body word
        WordPosition probe = (target_start + target_end) / 2;

        auto *v = isr2.seek(probe);
        CHECK(v);
        CHECK_EQ(v->doc_num, 400u);
        CHECK_EQ(v->pos, target_end);
        CHECK_EQ(isr2.getDocumentStart(), target_start);
        CHECK_EQ(isr2.getCurrentDocumentLength(), DOC_LEN);
    }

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