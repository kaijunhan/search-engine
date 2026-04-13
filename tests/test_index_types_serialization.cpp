#include "GenericHashBlob.h"
#include "StringLib.h"
#include "index_types.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace Self;

static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name)                                                                                 \
    std::cout << "  [ RUN  ] " << #name << std::endl;                                              \
    try {                                                                                          \
        test_##name();                                                                             \
        std::cout << "  [ PASS ] " << #name << std::endl;                                          \
        tests_passed++;                                                                            \
    } catch (...) {                                                                                \
        std::cout << "  [ FAIL ] " << #name << std::endl;                                          \
        tests_failed++;                                                                            \
    }

#define ASSERT_TRUE(x)                                                                             \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << "    ASSERT_TRUE failed: " << #x << std::endl;                            \
            throw std::runtime_error("assertion failed");                                          \
        }                                                                                          \
    } while (0)

#define ASSERT_EQ(a, b)                                                                            \
    do {                                                                                           \
        if ((a) != (b)) {                                                                          \
            std::cerr << "    ASSERT_EQ failed: " << #a << " = " << (a) << ", " << #b << " = "     \
                      << (b) << std::endl;                                                         \
            throw std::runtime_error("assertion failed");                                          \
        }                                                                                          \
    } while (0)

#define ASSERT_NULL(x)                                                                             \
    do {                                                                                           \
        if ((x) != nullptr) {                                                                      \
            std::cerr << "    ASSERT_NULL failed: " << #x << std::endl;                            \
            throw std::runtime_error("assertion failed");                                          \
        }                                                                                          \
    } while (0)

static bool SelfStringEqual(const Self::string &a, const Self::string &b) { return a == b; }
static uint64_t SelfStringHash(const Self::string &k) { return strHash(k); }

class TestDocEndPostingList : public DocEndPostingList {
  public:
    char *serialize(char *buffer, char *end) const { return write(buffer, end); }
};

static std::vector<DocEndPost> readDocEndPosts(const char *buffer, size_t bytes) {
    ASSERT_TRUE(bytes >= sizeof(DocEndDiskHeader));

    const auto *header = reinterpret_cast<const DocEndDiskHeader *>(buffer);
    const char *ptr =
        buffer + sizeof(DocEndDiskHeader) + header->num_skip_nodes * sizeof(Index::SkipNode);
    const char *end = buffer + bytes;

    const Utf8 *utf8_ptr = reinterpret_cast<const Utf8 *>(ptr);
    const Utf8 *utf8_end = reinterpret_cast<const Utf8 *>(end);

    std::vector<DocEndPost> posts;
    posts.reserve(header->num_posts);
    for (uint32_t i = 0; i < header->num_posts; ++i) {
        posts.push_back(DocEndPost::readUTF8(&utf8_ptr, utf8_end));
    }
    ASSERT_EQ(reinterpret_cast<const char *>(utf8_ptr), end);
    return posts;
}

static std::vector<AnchorTextPost> readAnchorPosts(const char *buffer, uint32_t num_posts) {
    const auto *header = reinterpret_cast<const AnchorTextDiskHeader *>(buffer);
    const char *ptr =
        buffer + sizeof(AnchorTextDiskHeader) + header->num_skip_nodes * sizeof(Index::SkipNode);
    const char *end = buffer + header->posting_list_size;

    const Utf8 *utf8_ptr = reinterpret_cast<const Utf8 *>(ptr);
    const Utf8 *utf8_end = reinterpret_cast<const Utf8 *>(end);

    std::vector<AnchorTextPost> posts;
    posts.reserve(num_posts);
    for (uint32_t i = 0; i < num_posts; ++i) {
        posts.push_back(AnchorTextPost::readUTF8(&utf8_ptr, utf8_end));
    }
    ASSERT_EQ(reinterpret_cast<const char *>(utf8_ptr), end);
    return posts;
}

static size_t sumDocEndBytes(const std::vector<DocEndPost> &posts) {
    size_t total = 0;
    for (const auto &post : posts) {
        total += post.bytesUTF8();
    }
    return total;
}

static size_t sumPostBytes(const Self::vector<Post> &posts) {
    size_t total = 0;
    for (size_t i = 0; i < posts.size(); ++i) {
        total += posts[i].bytesUTF8();
    }
    return total;
}

static size_t sumAnchorBytes(const std::vector<AnchorTextPost> &posts) {
    size_t total = 0;
    for (const auto &post : posts) {
        total += post.bytesUTF8();
    }
    return total;
}

void test_doc_end_posting_list() {
    TestDocEndPostingList pl;
    std::vector<DocEndPost> expected;

    WordPosition prev_pos = 0;
    auto add = [&](WordPosition pos, DocumentNumber doc_num) {
        const uint32_t delta =
            expected.empty() ? static_cast<uint32_t>(pos) : static_cast<uint32_t>(pos - prev_pos);
        pl.insertDocEnd(pos, doc_num);
        expected.push_back({delta, doc_num});
        prev_pos = pos;
    };

    add(0, 0);
    add(127, 1);
    add(128, 127);

    WordPosition pos = 128;
    for (uint32_t i = 3; i < 130; ++i) {
        pos += (i % 2 == 0) ? 1u : (200u + i);
        add(pos, i * 257);
    }

    const Index index = pl.buildIndex();
    const size_t expected_bytes =
        sizeof(DocEndDiskHeader) + index.skip_nodes.size() * sizeof(Index::SkipNode) +
        sumDocEndBytes(expected);

    ASSERT_EQ(pl.bytesRequired(), expected_bytes);
    ASSERT_EQ(index.skip_nodes.size(), 1u);

    std::vector<char> buffer(pl.bytesRequired() + 1, '\0');
    char *written_end = pl.serialize(buffer.data(), buffer.data() + buffer.size());
    ASSERT_EQ(static_cast<size_t>(written_end - buffer.data()), pl.bytesRequired());

    const auto *header = reinterpret_cast<const DocEndDiskHeader *>(buffer.data());
    ASSERT_EQ(header->num_skip_nodes, 1u);
    ASSERT_EQ(header->num_posts, expected.size());

    const auto *skip_nodes = reinterpret_cast<const Index::SkipNode *>(
        buffer.data() + sizeof(DocEndDiskHeader));
    ASSERT_EQ(skip_nodes[0].word_location, index.skip_nodes[0].word_location);
    ASSERT_EQ(skip_nodes[0].offset, index.skip_nodes[0].offset);

    const auto actual = readDocEndPosts(buffer.data(), pl.bytesRequired());
    ASSERT_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        ASSERT_EQ(actual[i].delta, expected[i].delta);
        ASSERT_EQ(actual[i].doc_num, expected[i].doc_num);
    }
}

void test_posting_list() {
    PostingList pl;
    std::vector<uint32_t> expected_deltas;

    WordPosition prev_pos = 0;
    auto add = [&](WordPosition pos, DocumentNumber doc_num) {
        const uint32_t delta = expected_deltas.empty() ? static_cast<uint32_t>(pos)
                                                       : static_cast<uint32_t>(pos - prev_pos);
        pl.insertPost(pos, doc_num);
        expected_deltas.push_back(delta);
        prev_pos = pos;
    };

    add(0, 0);
    add(127, 0);
    add(128, 1);
    add(16384, 1);
    add(16385, 2);

    WordPosition pos = 16385;
    DocumentNumber doc_num = 2;
    uint32_t expected_doc_occurrences = 3;
    for (uint32_t i = 5; i < 130; ++i) {
        pos += (i % 3 == 0) ? 1u : (130u + i);
        if (i % 4 == 0) {
            ++doc_num;
            ++expected_doc_occurrences;
        }
        add(pos, doc_num);
    }

    HashTable<Self::string, PostingList> table(SelfStringEqual, SelfStringHash, 1);
    table.Find(Self::string("posting"), pl);
    table.Optimize();

    const size_t expected_blob_bytes = GenericHashBlob::BytesRequired(&table, PostingListSerializer);
    GenericHashBlob *blob = GenericHashBlob::Create(&table, PostingListSerializer);
    ASSERT_TRUE(blob != nullptr);
    ASSERT_EQ(blob->BlobSize, expected_blob_bytes);

    const GenericSerialTuple *tuple = blob->Find("posting");
    ASSERT_TRUE(tuple != nullptr);
    ASSERT_NULL(blob->Find("missing-posting"));

    const auto *header = reinterpret_cast<const PostingListDiskHeader *>(tuple->ValueDataPtr());
    ASSERT_EQ(header->posting_list_size, pl.bytesRequired());
    ASSERT_EQ(header->num_doc_occurrences, expected_doc_occurrences);
    ASSERT_EQ(header->num_skip_nodes, 1u);
    ASSERT_EQ(header->num_posts, expected_deltas.size());

    const Index index = pl.buildIndex();
    ASSERT_EQ(index.skip_nodes.size(), 1u);
    const auto *skip_nodes = reinterpret_cast<const Index::SkipNode *>(
        tuple->ValueDataPtr() + sizeof(PostingListDiskHeader));
    ASSERT_EQ(skip_nodes[0].word_location, index.skip_nodes[0].word_location);
    ASSERT_EQ(skip_nodes[0].offset, index.skip_nodes[0].offset);

    PostingList round_trip = PostingList::ReadPostingList(tuple->ValueDataPtr());
    const auto &actual_posts = round_trip.getPosts();
    ASSERT_EQ(round_trip.getNumDocOccurrences(), expected_doc_occurrences);
    ASSERT_EQ(actual_posts.size(), expected_deltas.size());
    ASSERT_EQ(header->posting_list_size,
              sizeof(PostingListDiskHeader) + index.skip_nodes.size() * sizeof(Index::SkipNode) +
                  sumPostBytes(actual_posts));
    for (size_t i = 0; i < expected_deltas.size(); ++i) {
        ASSERT_EQ(actual_posts[i].delta, expected_deltas[i]);
    }

    GenericHashBlob::Discard(blob);
}

void test_anchor_text_posting_list() {
    AnchorTextPostingList pl;
    std::vector<AnchorTextPost> expected;

    WordPosition prev_pos = 0;
    auto add = [&](WordPosition pos, uint8_t freq) {
        const uint32_t delta =
            expected.empty() ? static_cast<uint32_t>(pos) : static_cast<uint32_t>(pos - prev_pos);
        pl.insertPost(pos, freq);
        expected.push_back({delta, freq});
        prev_pos = pos;
    };

    add(0, 0);
    add(127, 1);
    add(128, 127);
    add(16384, 128);
    add(16385, 255);

    WordPosition pos = 16385;
    for (uint32_t i = 5; i < 130; ++i) {
        pos += (i % 5 == 0) ? 1u : (190u + i);
        add(pos, static_cast<uint8_t>((i * 37) % 256));
    }

    HashTable<Self::string, AnchorTextPostingList> table(SelfStringEqual, SelfStringHash, 1);
    table.Find(Self::string("anchor"), pl);
    table.Optimize();

    const size_t expected_blob_bytes =
        GenericHashBlob::BytesRequired(&table, AnchorTextPostingListSerializer);
    GenericHashBlob *blob = GenericHashBlob::Create(&table, AnchorTextPostingListSerializer);
    ASSERT_TRUE(blob != nullptr);
    ASSERT_EQ(blob->BlobSize, expected_blob_bytes);

    const GenericSerialTuple *tuple = blob->Find("anchor");
    ASSERT_TRUE(tuple != nullptr);
    ASSERT_NULL(blob->Find("missing-anchor"));

    const auto *header = reinterpret_cast<const AnchorTextDiskHeader *>(tuple->ValueDataPtr());
    ASSERT_EQ(header->posting_list_size, pl.bytesRequired());
    ASSERT_EQ(header->num_skip_nodes, 1u);

    const Index index = pl.buildIndex();
    ASSERT_EQ(index.skip_nodes.size(), 1u);
    const auto *skip_nodes = reinterpret_cast<const Index::SkipNode *>(
        tuple->ValueDataPtr() + sizeof(AnchorTextDiskHeader));
    ASSERT_EQ(skip_nodes[0].word_location, index.skip_nodes[0].word_location);
    ASSERT_EQ(skip_nodes[0].offset, index.skip_nodes[0].offset);

    const auto actual = readAnchorPosts(tuple->ValueDataPtr(), expected.size());
    ASSERT_EQ(actual.size(), expected.size());
    ASSERT_EQ(header->posting_list_size,
              sizeof(AnchorTextDiskHeader) + index.skip_nodes.size() * sizeof(Index::SkipNode) +
                  sumAnchorBytes(actual));
    for (size_t i = 0; i < expected.size(); ++i) {
        ASSERT_EQ(actual[i].delta, expected[i].delta);
        ASSERT_EQ(actual[i].log_count, expected[i].log_count);
    }

    GenericHashBlob::Discard(blob);
}

int main() {
    std::cout << "\n====== Index Types Serialization Test Suite ======\n\n";

    TEST(doc_end_posting_list);
    TEST(posting_list);
    TEST(anchor_text_posting_list);

    std::cout << "\n====== Results ======\n";
    std::cout << "  Passed: " << tests_passed << std::endl;
    std::cout << "  Failed: " << tests_failed << std::endl;
    std::cout << "  Total:  " << tests_passed + tests_failed << std::endl;

    if (tests_failed > 0) {
        std::cout << "\n  *** SOME TESTS FAILED ***\n" << std::endl;
        return 1;
    }

    std::cout << "\n  All tests passed!\n" << std::endl;
    return 0;
}
