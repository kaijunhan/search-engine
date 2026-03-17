// test_generic_hashblob.cpp
//
// Simple assert-based test suite for GenericHashBlob.
//
// Build & run:
//   c++ -std=c++20 -o test_generic_hashblob test_generic_hashblob.cpp Common.cpp -I.
//   ./test_generic_hashblob

#include "GenericHashBlobSerializers.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "../../index_builder/indexer/index_types.h"

using namespace Self;

// ================================================================
// Helpers
// ================================================================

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

#define ASSERT_EQ(a, b)                                                                            \
    do {                                                                                           \
        if ((a) != (b)) {                                                                          \
            std::cerr << "    ASSERT_EQ failed: " << #a << " = " << (a) << ", " << #b << " = "     \
                      << (b) << std::endl;                                                         \
            throw std::runtime_error("assertion failed");                                          \
        }                                                                                          \
    } while (0)

#define ASSERT_TRUE(x)                                                                             \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << "    ASSERT_TRUE failed: " << #x << std::endl;                            \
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

// ================================================================
// Test 1: size_t using pre-built SizeTSerializer
// ================================================================

void test_size_t_basic() {
    // Build a hash table of string -> size_t
    HashTable<const char *, size_t> table(CompareEqual, strHash, 8);

    std::vector<std::string> keys = {"apple", "banana", "cherry"};
    for (size_t i = 0; i < keys.size(); i++) {
        table.Find(keys[i].c_str(), i + 1);
    }
    table.Optimize();

    // Serialize with the pre-built SizeTSerializer from GenericHashBlobSerializers.h
    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);
    ASSERT_TRUE(blob != nullptr);
    ASSERT_EQ(blob->MagicNumber, GENERIC_HASH_BLOB_MAGIC_NUMBER);
    ASSERT_EQ(blob->Version, GENERIC_HASH_BLOB_VERSION);

    // Find each key and verify value
    for (size_t i = 0; i < keys.size(); i++) {
        const GenericSerialTuple *result = blob->Find(keys[i].c_str());
        ASSERT_TRUE(result != nullptr);
        size_t val = serializers::FixedRead<size_t>(result->ValueDataPtr());
        ASSERT_EQ(val, i + 1);
    }

    // Key not present should return nullptr
    ASSERT_NULL(blob->Find("dragonfruit"));

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 2: Custom struct as value type
// ================================================================

struct Point {
    int32_t x, y;
};

// Point is trivially copyable, so we can use the generic helper.
// For non-trivially-copyable custom structs, define bytesRequired/write/read
// manually (see VarLenValue below or PostingList in index_types.h).
static const ValueSerializer<Point> PointSerializer = serializers::MakeFixedSerializer<Point>();

void test_custom_struct() {
    HashTable<const char *, Point> table(CompareEqual, strHash, 4);

    std::string k1 = "origin";
    std::string k2 = "offset";
    table.Find(k1.c_str(), Point{0, 0});
    table.Find(k2.c_str(), Point{42, -7});
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, PointSerializer);

    // Verify origin
    const GenericSerialTuple *r1 = blob->Find("origin");
    ASSERT_TRUE(r1 != nullptr);
    Point p1 = serializers::FixedRead<Point>(r1->ValueDataPtr());
    ASSERT_EQ(p1.x, 0);
    ASSERT_EQ(p1.y, 0);

    // Verify offset
    const GenericSerialTuple *r2 = blob->Find("offset");
    ASSERT_TRUE(r2 != nullptr);
    Point p2 = serializers::FixedRead<Point>(r2->ValueDataPtr());
    ASSERT_EQ(p2.x, 42);
    ASSERT_EQ(p2.y, -7);

    ASSERT_NULL(blob->Find("missing"));

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 3: Variable-length value (simulating PostingList-like data)
// ================================================================

struct VarLenValue {
    uint32_t count;
    uint32_t *data; // dynamically sized
};

size_t VarLenBytesRequired(const VarLenValue &v) {
    return sizeof(uint32_t) + v.count * sizeof(uint32_t);
}

char *WriteVarLen(char *buf, char *end, const VarLenValue &v) {
    size_t needed = VarLenBytesRequired(v);
    assert(buf + needed <= end);
    memcpy(buf, &v.count, sizeof(uint32_t));
    buf += sizeof(uint32_t);
    if (v.count > 0 && v.data) {
        memcpy(buf, v.data, v.count * sizeof(uint32_t));
    }
    buf += v.count * sizeof(uint32_t);
    return buf;
}

VarLenValue ReadVarLen(const char *buf) {
    VarLenValue v;
    memcpy(&v.count, buf, sizeof(uint32_t));
    buf += sizeof(uint32_t);
    v.data = const_cast<uint32_t *>(reinterpret_cast<const uint32_t *>(buf));
    return v;
}

static const ValueSerializer<VarLenValue> VarLenSerializer = {VarLenBytesRequired, WriteVarLen};

void test_variable_length_value() {
    // Two entries with different-sized arrays
    uint32_t data_short[] = {10, 20};
    uint32_t data_long[] = {100, 200, 300, 400, 500};

    VarLenValue short_val = {2, data_short};
    VarLenValue long_val = {5, data_long};

    HashTable<const char *, VarLenValue> table(CompareEqual, strHash, 4);
    std::string k1 = "short";
    std::string k2 = "long";
    table.Find(k1.c_str(), short_val);
    table.Find(k2.c_str(), long_val);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, VarLenSerializer);

    // Verify short
    const GenericSerialTuple *r1 = blob->Find("short");
    ASSERT_TRUE(r1 != nullptr);
    VarLenValue v1 = ReadVarLen(r1->ValueDataPtr());
    ASSERT_EQ(v1.count, 2u);
    ASSERT_EQ(v1.data[0], 10u);
    ASSERT_EQ(v1.data[1], 20u);

    // Verify long
    const GenericSerialTuple *r2 = blob->Find("long");
    ASSERT_TRUE(r2 != nullptr);
    VarLenValue v2 = ReadVarLen(r2->ValueDataPtr());
    ASSERT_EQ(v2.count, 5u);
    ASSERT_EQ(v2.data[0], 100u);
    ASSERT_EQ(v2.data[4], 500u);

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 4: Empty hash table
// ================================================================

void test_empty_table() {
    HashTable<const char *, size_t> table(CompareEqual, strHash, 4);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);
    ASSERT_TRUE(blob != nullptr);
    ASSERT_NULL(blob->Find("anything"));

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 5: Single entry
// ================================================================

void test_single_entry() {
    HashTable<const char *, size_t> table(CompareEqual, strHash, 1);
    std::string key = "only";
    table.Find(key.c_str(), (size_t)999);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    const GenericSerialTuple *r = blob->Find("only");
    ASSERT_TRUE(r != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r->ValueDataPtr()), (size_t)999);

    ASSERT_NULL(blob->Find("other"));

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 6: Many entries (stress the bucket chains)
// ================================================================

void test_many_entries() {
    const int N = 500;
    HashTable<const char *, size_t> table(CompareEqual, strHash, 16);

    // Generate keys: "key_000", "key_001", ..., "key_499"
    std::vector<std::string> keys;
    keys.reserve(N);
    for (int i = 0; i < N; i++) {
        char buf[16];
        snprintf(buf, sizeof(buf), "key_%03d", i);
        keys.emplace_back(buf);
    }

    for (int i = 0; i < N; i++) {
        table.Find(keys[i].c_str(), (size_t)(i * 10));
    }
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    // Verify every key
    for (int i = 0; i < N; i++) {
        const GenericSerialTuple *r = blob->Find(keys[i].c_str());
        ASSERT_TRUE(r != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r->ValueDataPtr()), (size_t)(i * 10));
    }

    // Verify a missing key
    ASSERT_NULL(blob->Find("key_999"));

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 7: Long keys
// ================================================================

void test_long_keys() {
    HashTable<const char *, size_t> table(CompareEqual, strHash, 4);

    std::string long_key(1000, 'x');     // 1000 x's
    std::string another_long(1000, 'y'); // 1000 y's
    table.Find(long_key.c_str(), (size_t)1);
    table.Find(another_long.c_str(), (size_t)2);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    const GenericSerialTuple *r1 = blob->Find(long_key.c_str());
    ASSERT_TRUE(r1 != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r1->ValueDataPtr()), (size_t)1);

    const GenericSerialTuple *r2 = blob->Find(another_long.c_str());
    ASSERT_TRUE(r2 != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r2->ValueDataPtr()), (size_t)2);

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 8: BytesRequired consistency
// ================================================================

void test_bytes_required_consistency() {
    HashTable<const char *, size_t> table(CompareEqual, strHash, 8);

    std::vector<std::string> keys = {"a", "bb", "ccc", "dddd"};
    for (size_t i = 0; i < keys.size(); i++) {
        table.Find(keys[i].c_str(), i);
    }
    table.Optimize();

    size_t expected = GenericHashBlob::BytesRequired(&table, SizeTSerializer);
    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);
    ASSERT_EQ(blob->BlobSize, expected);

    GenericHashBlob::Discard(blob);
}

// Test 9: PostingListData

/*
static const ValueSerializer<PostingList> PostingListSerializer = {PostingListBytesRequired,
                                                                   WritePostingList};

void test_posting_list() {
    HashTable<const char *, PostingList> table(CompareEqual, strHash, 4);

    PostingList pl1;
    pl1.header = {3, 3, 1};
    pl1.index = nullptr;
    pl1.posts = {Post{10}, Post{20}, Post{30}};

    PostingList pl2;
    pl2.header = {5, 5, 2};
    pl2.index = nullptr;
    pl2.posts = {Post{100}, Post{200}, Post{300}, Post{400}, Post{500}};

    table.Find("doc1", pl1);
    table.Find("doc2", pl2);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, PostingListSerializer);

    // Verify pl1
    const GenericSerialTuple *r1 = blob->Find("doc1");
    ASSERT_TRUE(r1 != nullptr);
    PostingList out1 = ReadPostingList(r1->ValueDataPtr());
    ASSERT_EQ(out1.header.size, 3u);
    ASSERT_EQ(out1.header.num_occurrences, 3u);
    ASSERT_EQ(out1.header.num_doc_occurrences, 1u);
    ASSERT_EQ(out1.posts.size(), 3u);
    ASSERT_EQ(out1.posts[0].delta, 10u);
    ASSERT_EQ(out1.posts[1].delta, 20u);
    ASSERT_EQ(out1.posts[2].delta, 30u);

    // Verify pl2
    const GenericSerialTuple *r2 = blob->Find("doc2");
    ASSERT_TRUE(r2 != nullptr);
    PostingList out2 = ReadPostingList(r2->ValueDataPtr());
    ASSERT_EQ(out2.header.size, 5u);
    ASSERT_EQ(out2.header.num_occurrences, 5u);
    ASSERT_EQ(out2.header.num_doc_occurrences, 2u);
    ASSERT_EQ(out2.posts.size(), 5u);
    ASSERT_EQ(out2.posts[0].delta, 100u);
    ASSERT_EQ(out2.posts[4].delta, 500u);

    GenericHashBlob::Discard(blob);
}
*/

// ================================================================
// Test 10: GenericHashFile creation and mapping
// ================================================================

void test_generic_hash_file() {
    const char *test_filename = "test_blob.bin";

    // 1. Create a hash table and populate it
    HashTable<const char *, size_t> table(CompareEqual, strHash, 4);
    table.Find("file_key1", (size_t)100);
    table.Find("file_key2", (size_t)200);
    table.Optimize();

    // 2. Write it directly to a file using GenericHashFile write constructor
    {
        GenericHashFile writer(test_filename, &table, SizeTSerializer);
        ASSERT_TRUE(writer.Blob() != nullptr);
        ASSERT_EQ(writer.Blob()->MagicNumber, GENERIC_HASH_BLOB_MAGIC_NUMBER);
    } // writer goes out of scope here, unmapping the file

    // 3. Read it back using GenericHashFile read-only constructor
    {
        GenericHashFile reader(test_filename);
        const GenericHashBlob *blob = reader.Blob();
        ASSERT_TRUE(blob != nullptr);

        // Verify contents
        const GenericSerialTuple *r1 = blob->Find("file_key1");
        ASSERT_TRUE(r1 != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r1->ValueDataPtr()), (size_t)100);

        const GenericSerialTuple *r2 = blob->Find("file_key2");
        ASSERT_TRUE(r2 != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r2->ValueDataPtr()), (size_t)200);

        ASSERT_NULL(blob->Find("file_key_missing"));
    } // reader goes out of scope, unmapping the file

    // 4. Cleanup the temporary test file
    remove(test_filename);
}

// ================================================================
// Main
// ================================================================

int main() {
    std::cout << "\n====== GenericHashBlob Test Suite ======\n\n";

    TEST(size_t_basic);
    TEST(custom_struct);
    TEST(variable_length_value);
    TEST(empty_table);
    TEST(single_entry);
    TEST(many_entries);
    TEST(long_keys);
    TEST(bytes_required_consistency);
    // TEST(posting_list);
    TEST(generic_hash_file);
    TEST(generic_hash_file);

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