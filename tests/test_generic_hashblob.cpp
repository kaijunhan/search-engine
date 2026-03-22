#include "GenericHashBlobSerializers.h"
#include "index_types.h"
#include "StringLib.h"
#include <cassert>
#include <cstring>
#include <iostream>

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

static bool SelfStringEqual(const Self::string &a, const Self::string &b) { return a == b; }
static uint64_t SelfStringHash(const Self::string &k) { return strHash(k); }

static HashTable<Self::string, size_t> makeSizeTTable(int buckets = 8) {
    return HashTable<Self::string, size_t>(SelfStringEqual, SelfStringHash, buckets);
}

// ================================================================
// Test 1: size_t basic
// ================================================================

void test_size_t_basic() {
    auto table = makeSizeTTable();

    Self::string keys[] = {"apple", "banana", "cherry"};
    for (size_t i = 0; i < 3; i++) {
        table.Find(keys[i], i + 1);
    }
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);
    ASSERT_TRUE(blob != nullptr);
    ASSERT_EQ(blob->MagicNumber, GENERIC_HASH_BLOB_MAGIC_NUMBER);
    ASSERT_EQ(blob->Version, GENERIC_HASH_BLOB_VERSION);

    for (size_t i = 0; i < 3; i++) {
        const GenericSerialTuple *result = blob->Find(keys[i]);
        ASSERT_TRUE(result != nullptr);
        size_t val = serializers::FixedRead<size_t>(result->ValueDataPtr());
        ASSERT_EQ(val, i + 1);
    }

    ASSERT_NULL(blob->Find(Self::string("dragonfruit")));
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 2: Custom struct as value type
// ================================================================

struct Point {
    int32_t x, y;
};

static const ValueSerializer<Point> PointSerializer = serializers::MakeFixedSerializer<Point>();

void test_custom_struct() {
    HashTable<Self::string, Point> table(SelfStringEqual, SelfStringHash, 4);

    table.Find(Self::string("origin"), Point{0, 0});
    table.Find(Self::string("offset"), Point{42, -7});
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, PointSerializer);

    const GenericSerialTuple *r1 = blob->Find("origin");
    ASSERT_TRUE(r1 != nullptr);
    Point p1 = serializers::FixedRead<Point>(r1->ValueDataPtr());
    ASSERT_EQ(p1.x, 0);
    ASSERT_EQ(p1.y, 0);

    const GenericSerialTuple *r2 = blob->Find("offset");
    ASSERT_TRUE(r2 != nullptr);
    Point p2 = serializers::FixedRead<Point>(r2->ValueDataPtr());
    ASSERT_EQ(p2.x, 42);
    ASSERT_EQ(p2.y, -7);

    ASSERT_NULL(blob->Find("missing"));
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 3: Variable-length value
// ================================================================

struct VarLenValue {
    uint32_t count;
    uint32_t *data;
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
    uint32_t data_short[] = {10, 20};
    uint32_t data_long[] = {100, 200, 300, 400, 500};
    VarLenValue short_val = {2, data_short};
    VarLenValue long_val = {5, data_long};

    HashTable<Self::string, VarLenValue> table(SelfStringEqual, SelfStringHash, 4);
    table.Find(Self::string("short"), short_val);
    table.Find(Self::string("long"), long_val);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, VarLenSerializer);

    const GenericSerialTuple *r1 = blob->Find("short");
    ASSERT_TRUE(r1 != nullptr);
    VarLenValue v1 = ReadVarLen(r1->ValueDataPtr());
    ASSERT_EQ(v1.count, 2u);
    ASSERT_EQ(v1.data[0], 10u);
    ASSERT_EQ(v1.data[1], 20u);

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
    auto table = makeSizeTTable(4);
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
    auto table = makeSizeTTable(1);
    table.Find(Self::string("only"), (size_t)999);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    const GenericSerialTuple *r = blob->Find("only");
    ASSERT_TRUE(r != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r->ValueDataPtr()), (size_t)999);
    ASSERT_NULL(blob->Find("other"));
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 6: Many entries
// ================================================================

void test_many_entries() {
    const int N = 500;
    auto table = makeSizeTTable(16);

    Self::vector<Self::string> keys;
    keys.reserve(N);
    for (int i = 0; i < N; i++) {
        char buf[16];
        snprintf(buf, sizeof(buf), "key_%03d", i);
        keys.pushBack(Self::string(buf));
    }

    for (int i = 0; i < N; i++) {
        table.Find(keys[i], (size_t)(i * 10));
    }
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    for (int i = 0; i < N; i++) {
        const GenericSerialTuple *r = blob->Find(keys[i]);
        ASSERT_TRUE(r != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r->ValueDataPtr()), (size_t)(i * 10));
    }

    ASSERT_NULL(blob->Find("key_999"));
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 7: Long keys
// ================================================================

void test_long_keys() {
    auto table = makeSizeTTable(4);

    Self::string long_key;
    long_key.reserve(1001);
    for (int i = 0; i < 1000; ++i)
        long_key.pushBack('x');

    Self::string another_long;
    another_long.reserve(1001);
    for (int i = 0; i < 1000; ++i)
        another_long.pushBack('y');

    table.Find(long_key, (size_t)1);
    table.Find(another_long, (size_t)2);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    const GenericSerialTuple *r1 = blob->Find(long_key);
    ASSERT_TRUE(r1 != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r1->ValueDataPtr()), (size_t)1);

    const GenericSerialTuple *r2 = blob->Find(another_long);
    ASSERT_TRUE(r2 != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r2->ValueDataPtr()), (size_t)2);

    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 8: BytesRequired consistency
// ================================================================

void test_bytes_required_consistency() {
    auto table = makeSizeTTable(8);

    Self::string keys[] = {"a", "bb", "ccc", "dddd"};
    for (size_t i = 0; i < 4; i++) {
        table.Find(keys[i], i);
    }
    table.Optimize();

    size_t expected = GenericHashBlob::BytesRequired(&table, SizeTSerializer);
    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);
    ASSERT_EQ(blob->BlobSize, expected);
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 9: GenericHashFile creation and mapping
// ================================================================

void test_generic_hash_file() {
    const char *test_filename = "test_blob.bin";

    {
        auto table = makeSizeTTable(4);
        table.Find(Self::string("file_key1"), (size_t)100);
        table.Find(Self::string("file_key2"), (size_t)200);
        table.Optimize();

        GenericHashFile writer(test_filename, &table, SizeTSerializer);
        ASSERT_TRUE(writer.Blob() != nullptr);
        ASSERT_EQ(writer.Blob()->MagicNumber, GENERIC_HASH_BLOB_MAGIC_NUMBER);
    }

    {
        GenericHashFile reader(test_filename);
        const GenericHashBlob *blob = reader.Blob();
        ASSERT_TRUE(blob != nullptr);

        const GenericSerialTuple *r1 = blob->Find("file_key1");
        ASSERT_TRUE(r1 != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r1->ValueDataPtr()), (size_t)100);

        const GenericSerialTuple *r2 = blob->Find("file_key2");
        ASSERT_TRUE(r2 != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r2->ValueDataPtr()), (size_t)200);

        ASSERT_NULL(blob->Find("file_key_missing"));
    }

    remove(test_filename);
}

// ================================================================
// Test 10: Find with Self::string overload
// ================================================================

void test_find_self_string_overload() {
    auto table = makeSizeTTable(4);
    table.Find(Self::string("hello"), (size_t)42);
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    // find via Self::string overload
    Self::string key("hello");
    const GenericSerialTuple *r = blob->Find(key);
    ASSERT_TRUE(r != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r->ValueDataPtr()), (size_t)42);

    // find via const char* overload
    const GenericSerialTuple *r2 = blob->Find("hello");
    ASSERT_TRUE(r2 != nullptr);
    ASSERT_EQ(serializers::FixedRead<size_t>(r2->ValueDataPtr()), (size_t)42);

    ASSERT_NULL(blob->Find(Self::string("world")));
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 11: Collision handling
// ================================================================

void test_collision_handling() {
    // use 1 bucket to force all entries into same chain
    auto table = makeSizeTTable(1);
    Self::string keys[] = {"alpha", "beta", "gamma", "delta", "epsilon"};
    for (size_t i = 0; i < 5; i++) {
        table.Find(keys[i], i + 100);
    }
    table.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&table, SizeTSerializer);

    for (size_t i = 0; i < 5; i++) {
        const GenericSerialTuple *r = blob->Find(keys[i]);
        ASSERT_TRUE(r != nullptr);
        ASSERT_EQ(serializers::FixedRead<size_t>(r->ValueDataPtr()), i + 100);
    }

    GenericHashBlob::Discard(blob);
}


// ================================================================
// Test 12: Posting List with GenericHashBlob::Create
// ================================================================

void test_posting_list() {
    HashTable<Self::string, PostingList> inverted_word_index(SelfStringEqual, SelfStringHash, 16);

    Self::string keys[] = {"alpha", "beta", "gamma", "delta", "epsilon"};
    int num_tokens = 0;
    for (size_t i = 0; i < 5; i++) {
        PostingList p1;
        p1.insertPost(num_tokens++, i); // each posting list has one document with two words
        p1.insertPost(num_tokens++, i);
        inverted_word_index.Find(keys[i], p1);
    }
    inverted_word_index.Optimize();

    GenericHashBlob *blob = GenericHashBlob::Create(&inverted_word_index, PostingListSerializer);

    for (size_t i = 0; i < 5; i++) {
        const GenericSerialTuple *r = blob->Find(keys[i]);
        ASSERT_TRUE(r != nullptr);

        // read back the DiskHeader from the serialized value
        const auto *header =
            reinterpret_cast<const PostingList::DiskHeader *>(r->ValueDataPtr());
        ASSERT_EQ(header->num_doc_occurrences, 1u);       // one unique document per posting list
        ASSERT_EQ(header->prev_doc, (DocumentNumber)i);   // document number == i
        ASSERT_EQ(header->num_posts, 2u);                 // two posts each
    }

    ASSERT_NULL(blob->Find("missing_key"));
    GenericHashBlob::Discard(blob);
}

// ================================================================
// Test 13: Posting List with GenericHashFile (write to disk + read back)
// ================================================================

void test_posting_list_file() {
    const char *test_filename = "test_posting_list_blob.bin";

    Self::string keys[] = {"alpha", "beta", "gamma", "delta", "epsilon"};

    // Write phase
    {
        HashTable<Self::string, PostingList> inverted_word_index(SelfStringEqual, SelfStringHash, 16);

        int num_tokens = 0;
        for (size_t i = 0; i < 5; i++) {
            PostingList p1;
            p1.insertPost(num_tokens++, i);
            p1.insertPost(num_tokens++, i);
            inverted_word_index.Find(keys[i], p1);
        }
        inverted_word_index.Optimize();

        GenericHashFile writer(test_filename, &inverted_word_index, PostingListSerializer);
        ASSERT_TRUE(writer.Blob() != nullptr);
        ASSERT_EQ(writer.Blob()->MagicNumber, GENERIC_HASH_BLOB_MAGIC_NUMBER);
    }

    // Read phase — mmap the file back and verify all entries
    {
        GenericHashFile reader(test_filename);
        const GenericHashBlob *blob = reader.Blob();
        ASSERT_TRUE(blob != nullptr);

        for (size_t i = 0; i < 5; i++) {
            const GenericSerialTuple *r = blob->Find(keys[i]);
            ASSERT_TRUE(r != nullptr);

            const auto *header =
                reinterpret_cast<const PostingList::DiskHeader *>(r->ValueDataPtr());
            ASSERT_EQ(header->num_doc_occurrences, 1u);
            ASSERT_EQ(header->prev_doc, (DocumentNumber)i);
            ASSERT_EQ(header->num_posts, 2u);
        }

        ASSERT_NULL(blob->Find("missing_key"));
    }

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
    TEST(generic_hash_file);
    TEST(find_self_string_overload);
    TEST(collision_handling);
    TEST(posting_list);
    TEST(posting_list_file);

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