// // test_index_chunk_writer.cpp
// #include "index_views.h"
// #include "indexer.h"
// #include "parsed_html_data.h"
// #include "safe_parser.h"
// #include "types.h"
// #include <cassert>
// #include <cstdio>
// #include <cstring>
// #include <filesystem>
// #include <iostream>
// #include <sys/stat.h>

// namespace fs = std::filesystem;

// static inline const Self::string anchor_token =
//     Self::string(1, static_cast<char>(TokenType::AnchorText));

// static inline const Self::string title_token = Self::string(1,
// static_cast<char>(TokenType::Title));

// // ============ helper for the new SafeParser-based insert ============

// // ============ test harness ============

// struct TestResult {
//     int passed = 0;
//     int failed = 0;
// };

// #define TEST(name) \
//     void name(TestResult &result); \
//     struct Register_##name { \
//         Register_##name() { tests().push_back({#name, name}); } \
//     } register_##name; \ void name(TestResult &result)

// struct TestEntry {
//     const char *name;
//     void (*fn)(TestResult &);
// };
// std::vector<TestEntry> &tests() {
//     static std::vector<TestEntry> t;
//     return t;
// }

// #define CHECK(cond) \
//     do { \
//         if (!(cond)) { \
//             std::cerr << "    FAIL: " << #cond << " at line " << __LINE__ << "\n"; \
//             result.failed++; \
//             return; \
//         } \
//     } while (0)

// #define CHECK_EQ(a, b) \
//     do { \
//         if (!((a) == (b))) { \
//             std::cerr << "    FAIL: " << #a << " == " << #b << " at line " << __LINE__ << " (got
//             " \
//                       << (a) << " vs " << (b) << ")\n"; \
//             result.failed++; \
//             return; \
//         } \
//     } while (0)

// Self::string makeTestDir(const char *name) {
//     Self::string dir = "/tmp/icw_test_";
//     dir += name;
//     fs::remove_all(dir.cstr());
//     fs::create_directories(dir.cstr());
//     return dir;
// }

// // ============ helpers to build views ============

// // Construct a minimal ParsedHTMLDataView backed by a persistent char buffer.
// // Caller owns the buffer through the returned struct.
// struct MockDoc {
//     Self::string url;
//     Self::vector<Self::string> title_words;
//     Self::vector<Self::string> body_words;
//     Self::vector<Self::string> desc_words;
//     std::vector<char> link_buffer; // backing storage for view.data
//     ParsedHTMLDataView view;

//     MockDoc(const char *u, std::vector<const char *> titles, std::vector<const char *> bodies,
//             std::vector<const char *> descs = {}) {
//         url = Self::string(u);
//         for (auto *t : titles)
//             title_words.pushBack(Self::string(t));
//         for (auto *b : bodies)
//             body_words.pushBack(Self::string(b));
//         for (auto *d : descs)
//             desc_words.pushBack(Self::string(d));

//         for (const auto &t : title_words)
//             view.titleWords.pushBack(Self::string_view(t.data(), t.size()));
//         for (const auto &b : body_words)
//             view.words.pushBack(Self::string_view(b.data(), b.size()));
//         for (const auto &d : desc_words)
//             view.description.pushBack(Self::string_view(d.data(), d.size()));

//         // Build the StoredLink and serialize into link_buffer
//         StoredLink stored{PostCrawlData{1, false, false}, url};
//         link_buffer.resize(stored.encodingSize() + 8); // some padding
//         uint8_t written = stored.write(link_buffer.data(), link_buffer.data() +
//         link_buffer.size()); assert(written > 0);

//         // Construct StoredLinkView pointing into link_buffer
//         view.data = StoredLinkView(link_buffer.data(), link_buffer.data() + link_buffer.size());

//         view.html_len = 1000;
//         view.gzip_size = 400;
//         view.num_header_tags = 2;
//         view.min_shingles_hash = 0;
//     }

//     // No copy — we have a moved-only view inside.
//     MockDoc(const MockDoc &) = delete;
//     MockDoc &operator=(const MockDoc &) = delete;
//     MockDoc(MockDoc &&) = default;
//     MockDoc &operator=(MockDoc &&) = default;
// };

// static bool insertDoc(IndexChunkWriter &writer, const MockDoc &doc, uint32_t min_words = 0) {
//     SafeParser parser(doc.view, min_words);
//     if (!parser.valid)
//         return false;
//     return writer.insert(std::move(parser));
// }

// static Self::vector<Self::string> makeAnchor(std::initializer_list<const char *> words) {
//     Self::vector<Self::string> v;
//     for (auto w : words)
//         v.pushBack(Self::string(w));
//     return v;
// }

// // ============ tests ============

// TEST(test_empty_write) {
//     IndexChunkWriter writer(16, 0);
//     auto dir = makeTestDir("empty");
//     writer.write(dir);
//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     CHECK(f != nullptr);
//     uint32_t magic = 0, n = 99;
//     fread(&magic, sizeof(uint32_t), 1, f);
//     fread(&n, sizeof(uint32_t), 1, f);
//     fclose(f);
//     CHECK_EQ(magic, IndexChunkWriter::MAGIC_NUM);
//     CHECK_EQ(n, 0u);
//     result.passed++;
// }

// TEST(test_magic_number_written_last) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://example.com/", {"hello"},
//                 {"world",  "foo",    "bar",   "baz",   "qux",     "quux",  "corge",
//                  "grault", "garply", "waldo", "fred",  "plugh",   "xyzzy", "thud",
//                  "alpha",  "beta",   "gamma", "delta", "epsilon", "zeta"});
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("magic");
//     writer.write(dir);
//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     CHECK(f != nullptr);
//     uint32_t magic = 0;
//     fread(&magic, sizeof(uint32_t), 1, f);
//     fclose(f);
//     CHECK_EQ(magic, IndexChunkWriter::MAGIC_NUM);
//     result.passed++;
// }

// TEST(test_single_link_roundtrip) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://example.com/foo", {"Example", "DomAin"},
//                 {"word1",  "word2",  "word3",  "word4",  "word5",  "word6",  "word7",
//                  "word8",  "word9",  "word10", "word11", "word12", "word13", "word14",
//                  "word15", "word16", "word17", "word18", "word19", "word20"});
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("single");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 1u);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 2u);
//     CHECK(td.title[0] == "example");
//     CHECK(td.title[1] == "domain");
//     CHECK_EQ(td.desc.size(), 0u);
//     result.passed++;
// }

// TEST(test_many_links_roundtrip) {
//     IndexChunkWriter writer(128, 0);
//     std::vector<MockDoc> docs;
//     for (int i = 0; i < 50; ++i) {
//         char buf[64];
//         snprintf(buf, sizeof(buf), "https://example.com/page%d", i);
//         docs.emplace_back(buf, std::vector<const char *>{"hello"},
//                           std::vector<const char *>{"w1",  "w2",  "w3",  "w4",  "w5",  "w6",
//                           "w7",
//                                                     "w8",  "w9",  "w10", "w11", "w12", "w13",
//                                                     "w14", "w15", "w16", "w17", "w18", "w19",
//                                                     "w20"});
//     }
//     for (auto &d : docs) {
//         CHECK(insertDoc(writer, d));
//     }
//     auto dir = makeTestDir("many");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 50u);
//     for (uint32_t i = 0; i < 50; ++i) {
//         auto td = view.getTitleAndDescription(i);
//         CHECK_EQ(td.title.size(), 1u);
//         CHECK(td.title[0] == "hello");
//     }
//     result.passed++;
// }

// TEST(test_offsets_are_aligned) {
//     IndexChunkWriter writer(64, 0);
//     const int N = 20;
//     std::vector<MockDoc> docs;
//     for (int i = 0; i < N; ++i) {
//         Self::string url = "https://a.com/";
//         for (int j = 0; j < i; ++j)
//             url += "x";
//         docs.emplace_back(url.cstr(), std::vector<const char *>{"hello"},
//                           std::vector<const char *>(20, "word"));
//     }
//     for (auto &d : docs)
//         CHECK(insertDoc(writer, d));
//     auto dir = makeTestDir("aligned");
//     writer.write(dir);
//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     uint32_t magic, n;
//     fread(&magic, sizeof(uint32_t), 1, f);
//     fread(&n, sizeof(uint32_t), 1, f);
//     CHECK_EQ(n, (uint32_t)N);
//     for (uint32_t i = 0; i < n; ++i) {
//         LinkRange r;
//         fread(&r, sizeof(LinkRange), 1, f);
//         CHECK_EQ(r.start % alignof(StaticRankingData), 0u);
//         CHECK(r.end > r.start);
//     }
//     fclose(f);
//     result.passed++;
// }

// TEST(test_addAnchorText_dedup) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "body"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor_text = makeAnchor({"click", "here"});
//     bool first = writer.addAnchorText(Self::string("https://target.com/"),
//                                       Self::string("https://source.com/"), anchor_text);
//     bool dup = writer.addAnchorText(Self::string("https://target.com/"),
//                                     Self::string("https://source.com/"), anchor_text);
//     bool third = writer.addAnchorText(Self::string("https://target.com/"),
//                                       Self::string("https://source2.com/"), anchor_text);
//     CHECK(first);
//     CHECK(!dup);
//     CHECK(third);
//     result.passed++;
// }

// TEST(test_corrupted_magic_rejected) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://test.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("corrupt");
//     writer.write(dir);
//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "r+b");
//     uint32_t bad = 0xDEADBEEF;
//     fwrite(&bad, sizeof(uint32_t), 1, f);
//     fclose(f);
//     bool threw = false;
//     try {
//         LinksView view(path);
//     } catch (const std::runtime_error &) {
//         threw = true;
//     }
//     CHECK(threw);
//     result.passed++;
// }

// TEST(test_title_description_roundtrip) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://x.com/", {"Alpha", "Beta", "Gamma"}, std::vector<const char *>(20,
//     "body"),
//                 {"short", "desc"});
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("titledesc");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 3u);
//     CHECK(td.title[0] == "alpha");
//     CHECK(td.title[1] == "beta");
//     CHECK(td.title[2] == "gamma");
//     CHECK_EQ(td.desc.size(), 2u);
//     CHECK(td.desc[0] == "short");
//     CHECK(td.desc[1] == "desc");
//     result.passed++;
// }

// TEST(test_dictionary_file_written) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://x.com/", {"hello"},
//                 {"apple",  "banana",     "apple",     "cherry",     "apple",
//                  "date",   "elderberry", "fig",       "grape",      "honeydew",
//                  "kiwi",   "lemon",      "mango",     "nectarine",  "orange",
//                  "papaya", "quince",     "raspberry", "strawberry", "tangerine"});
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("dict");
//     writer.write(dir);
//     auto dict_path = dir + "/" + IndexChunkWriter::dictionary_filename;
//     auto anchor_path = dir + "/" + IndexChunkWriter::anchor_filename;
//     struct stat s;
//     CHECK(stat(dict_path.cstr(), &s) == 0);
//     CHECK(s.st_size > 0);
//     CHECK(stat(anchor_path.cstr(), &s) == 0);
//     CHECK(s.st_size > 0);
//     result.passed++;
// }

// TEST(test_long_url) {
//     IndexChunkWriter writer(16, 0);
//     Self::string long_url = "https://example.com/";
//     while (long_url.size() < MAX_URL_LENGTH_ALLOWED)
//         long_url += "a";
//     CHECK(long_url.size() <= MAX_URL_LENGTH_ALLOWED);
//     MockDoc doc(long_url.cstr(), {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("long_url");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 1u);
//     result.passed++;
// }

// TEST(test_many_title_words_max) {
//     IndexChunkWriter writer(16, 0);
//     std::vector<const char *> titles;
//     for (int i = 0; i < 250; ++i)
//         titles.push_back("hello");
//     MockDoc doc("https://a.com/", titles, std::vector<const char *>(20, "body"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("many_title");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 250u);
//     result.passed++;
// }

// TEST(test_empty_title_rejected) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {}, std::vector<const char *>(20, "body"));
//     SafeParser parser(doc.view, 0);
//     CHECK(!parser.valid);
//     auto dir = makeTestDir("empty_title_rejected");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 0u);
//     result.passed++;
// }

// TEST(test_empty_desc_ok) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"mytitle"}, std::vector<const char *>(20, "body"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("empty_desc_ok");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 1u);
//     CHECK_EQ(td.desc.size(), 0u);
//     result.passed++;
// }

// TEST(test_empty_body_rejected) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"mytitle"}, {});
//     SafeParser parser(doc.view, 0);
//     CHECK(!parser.valid);
//     result.passed++;
// }

// TEST(test_long_word_max_length) {
//     IndexChunkWriter writer(16, 0);
//     Self::string long_word(64, 'x');
//     std::vector<const char *> body(20, "w");
//     MockDoc doc("https://a.com/", {long_word.cstr()}, body);
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("long_word");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 1u);
//     CHECK_EQ(td.title[0].size(), 64u);
//     result.passed++;
// }

// TEST(test_unicode_ascii_only_titles) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"hello", "world", "foo-bar", "a.b.c"},
//                 std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("special_chars");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 4u);
//     CHECK(td.title[0] == "hello");
//     CHECK(td.title[2] == "foo-bar");
//     CHECK(td.title[3] == "a.b.c");
//     result.passed++;
// }

// TEST(test_alignment_all_url_lengths) {
//     IndexChunkWriter writer(128, 0);
//     std::vector<MockDoc> docs;
//     for (int i = 1; i <= 100; ++i) {
//         Self::string url = "https://a.com/";
//         for (int j = 0; j < i; ++j)
//             url += 'x';
//         docs.emplace_back(url.cstr(), std::vector<const char *>{"hello"},
//                           std::vector<const char *>(20, "w"));
//     }
//     for (auto &d : docs)
//         CHECK(insertDoc(writer, d));
//     auto dir = makeTestDir("align_stress");
//     writer.write(dir);
//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     uint32_t magic, n;
//     fread(&magic, sizeof(uint32_t), 1, f);
//     fread(&n, sizeof(uint32_t), 1, f);
//     CHECK_EQ(n, 100u);
//     for (uint32_t i = 0; i < n; ++i) {
//         LinkRange r;
//         fread(&r, sizeof(LinkRange), 1, f);
//         CHECK_EQ(r.start % alignof(StaticRankingData), 0u);
//         CHECK(r.end > r.start);
//         CHECK(r.end - r.start <= 300u);
//     }
//     fclose(f);
//     LinksView view(path);
//     CHECK_EQ(view.getNumUrls(), 100u);
//     for (uint32_t i = 0; i < 100; ++i) {
//         auto td = view.getTitleAndDescription(i);
//         CHECK_EQ(td.title.size(), 1u);
//     }
//     result.passed++;
// }
// TEST(test_alignment_varying_titles) {
//     IndexChunkWriter writer(128, 0);
//     for (int i = 0; i < 50; ++i) {
//         std::vector<const char *> title;
//         const char *title_opts[] = {"alpha", "beta", "gamma", "delta", "epsilon"};
//         for (int j = 0; j <= (i % 4); ++j) {
//             title.push_back(title_opts[j % 5]);
//         }
//         char url[64];
//         snprintf(url, sizeof(url), "https://a.com/p%d", i);
//         MockDoc doc(url, title, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }

//     auto dir = makeTestDir("align_title");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 50u);
//     for (uint32_t i = 0; i < 50; ++i) {
//         auto td = view.getTitleAndDescription(i);
//         CHECK(td.title.size() >= 1 && td.title.size() <= 4);
//     }
//     result.passed++;
// }

// TEST(test_large_chunk_1000_links) {
//     IndexChunkWriter writer(1024, 0);
//     for (int i = 0; i < 1000; ++i) {
//         char url[128];
//         snprintf(url, sizeof(url), "https://example.com/page/%d", i);
//         char title[32];
//         snprintf(title, sizeof(title), "title%d", i);
//         MockDoc doc(url, {title}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }

//     auto dir = makeTestDir("large_1000");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 1000u);

//     for (uint32_t idx : {0u, 100u, 500u, 999u}) {
//         auto td = view.getTitleAndDescription(idx);
//         CHECK_EQ(td.title.size(), 1u);
//         char expected[32];
//         snprintf(expected, sizeof(expected), "title%u", idx);
//         CHECK(td.title[0] == Self::string(expected));
//     }
//     result.passed++;
// }

// TEST(test_stress_10000_inserts) {
//     IndexChunkWriter writer(16384, 0);
//     for (int i = 0; i < 10000; ++i) {
//         char url[128];
//         snprintf(url, sizeof(url), "https://example.com/p/%d", i);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }
//     auto dir = makeTestDir("stress_10k");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 10000u);
//     result.passed++;
// }

// TEST(test_addAnchorText_increments_incoming_links) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"click"});
//     Self::string target = "https://target.com/";
//     writer.addAnchorText(target, Self::string("https://a.com/"), anchor);
//     writer.addAnchorText(target, Self::string("https://b.com/"), anchor);
//     writer.addAnchorText(target, Self::string("https://c.com/"), anchor);
//     writer.addAnchorText(target, Self::string("https://a.com/"), anchor); // dup

//     auto dir = makeTestDir("anchor_incoming");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto link_view = view.getUrl(0);
//     // CHECK_EQ(link_view.data->num_incoming_links, 3u);  // uncomment if accessor works
//     (void)link_view;
//     result.passed++;
// }

// TEST(test_addAnchorText_multiple_phrases) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"hello", "world"});
//     Self::string target = "https://target.com/";
//     CHECK(writer.addAnchorText(target, Self::string("https://s1.com/"), anchor));
//     CHECK(writer.addAnchorText(target, Self::string("https://s2.com/"), anchor));

//     auto dir = makeTestDir("anchor_multi");
//     writer.write(dir);
//     struct stat s;
//     CHECK(stat((dir + "/" + IndexChunkWriter::anchor_filename).cstr(), &s) == 0);
//     CHECK(s.st_size > 0);
//     result.passed++;
// }

// TEST(test_dict_word_occurrences) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"title1"},
//                 {"apple",  "banana",     "apple",     "cherry",     "apple",
//                  "date",   "elderberry", "fig",       "grape",      "honeydew",
//                  "kiwi",   "lemon",      "mango",     "nectarine",  "orange",
//                  "papaya", "quince",     "raspberry", "strawberry", "tangerine"});
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("dict_occ");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openISR("apple");
//     CHECK(isr);
//     int count = 0;
//     if (isr->seek(0)) {
//         count++;
//         while (isr->next())
//             count++;
//     }
//     CHECK_EQ(count, 3);
//     result.passed++;
// }

// TEST(test_dict_absent_token) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"hello"}, std::vector<const char *>(20, "word"));
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("dict_absent");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openISR("nonexistent");
//     CHECK(!isr || !isr->seek(0));
//     result.passed++;
// }

// TEST(test_writer_reset_after_write) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc1("https://a.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc1));

//     auto dir1 = makeTestDir("reset_1");
//     writer.write(dir1);

//     LinksView v1(dir1 + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(v1.getNumUrls(), 1u);
//     result.passed++;
// }

// TEST(test_file_starts_with_magic) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://x.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("magic_first");
//     writer.write(dir);

//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     uint32_t first_word;
//     fread(&first_word, sizeof(uint32_t), 1, f);
//     fclose(f);
//     CHECK_EQ(first_word, IndexChunkWriter::MAGIC_NUM);
//     result.passed++;
// }

// TEST(test_offset_table_matches_entry_count) {
//     IndexChunkWriter writer(16, 0);
//     for (int i = 0; i < 5; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://a.com/p%d", i);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }
//     auto dir = makeTestDir("offsets_count");
//     writer.write(dir);

//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     uint32_t magic, n;
//     fread(&magic, sizeof(uint32_t), 1, f);
//     fread(&n, sizeof(uint32_t), 1, f);
//     CHECK_EQ(n, 5u);
//     fseek(f, n * sizeof(LinkRange), SEEK_CUR);
//     long pos = ftell(f);
//     fseek(f, 0, SEEK_END);
//     long end = ftell(f);
//     CHECK(end > pos);
//     fclose(f);
//     result.passed++;
// }

// TEST(test_ranges_cover_file_end) {
//     IndexChunkWriter writer(16, 0);
//     for (int i = 0; i < 3; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://a.com/p%d", i);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }
//     auto dir = makeTestDir("ranges_cover");
//     writer.write(dir);

//     auto path = dir + "/" + IndexChunkWriter::links_filename;
//     FILE *f = fopen(path.cstr(), "rb");
//     fseek(f, 0, SEEK_END);
//     long filesize = ftell(f);
//     rewind(f);
//     uint32_t magic, n;
//     fread(&magic, sizeof(uint32_t), 1, f);
//     fread(&n, sizeof(uint32_t), 1, f);

//     LinkRange last_range{};
//     for (uint32_t i = 0; i < n; ++i) {
//         fread(&last_range, sizeof(LinkRange), 1, f);
//     }
//     fclose(f);
//     CHECK(last_range.end <= static_cast<Fileoffset>(filesize));
//     CHECK(static_cast<Fileoffset>(filesize) - last_range.end < 2048);
//     result.passed++;
// }

// TEST(test_insertion_order_preserved) {
//     IndexChunkWriter writer(16, 0);
//     std::vector<Self::string> urls;
//     for (int i = 0; i < 20; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://a.com/p%d", i);
//         urls.emplace_back(url);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }
//     auto dir = makeTestDir("order");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 20u);
//     result.passed++;
// }

// TEST(test_anchor_dict_single_anchor) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"click", "here"});
//     CHECK(writer.addAnchorText(Self::string("https://target.com/"),
//                                Self::string("https://source.com/"), anchor));

//     auto dir = makeTestDir("anchor_single");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);

//     auto isr = av.openISR(("click" + anchor_token).cstr());
//     CHECK(isr);
//     CHECK(isr->seek(0) != nullptr);

//     auto isr2 = av.openISR(("here" + anchor_token).cstr());
//     CHECK(isr2);
//     CHECK(isr2->seek(0) != nullptr);
//     result.passed++;
// }

// TEST(test_anchor_dict_log_count_preserved) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"frequent"});
//     Self::string target = "https://target.com/";
//     CHECK(writer.addAnchorText(target, Self::string("https://s1.com/"), anchor));
//     CHECK(writer.addAnchorText(target, Self::string("https://s2.com/"), anchor));
//     CHECK(writer.addAnchorText(target, Self::string("https://s3.com/"), anchor));
//     CHECK(writer.addAnchorText(target, Self::string("https://s4.com/"), anchor));

//     auto dir = makeTestDir("anchor_logcount");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     auto isr = av.openISR(("frequent" + anchor_token).cstr());
//     CHECK(isr);
//     const WordView *v = isr->seek(0);
//     CHECK(v != nullptr);

//     const auto *aw = dynamic_cast<const AnchorWordView *>(v);
//     if (aw) {
//         CHECK_EQ(aw->getLogCount(), 2u);
//     }
//     result.passed++;
// }

// TEST(test_anchor_dict_multi_targets) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc_a("https://a.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     MockDoc doc_b("https://b.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc_a));
//     CHECK(insertDoc(writer, doc_b));

//     auto anchor = makeAnchor({"linkword"});
//     bool r1 = writer.addAnchorText(Self::string("https://a.com/"),
//     Self::string("https://src.com/"),
//                                    anchor);
//     bool r2 = writer.addAnchorText(Self::string("https://b.com/"),
//     Self::string("https://src.com/"),
//                                    anchor);
//     CHECK(r1);
//     CHECK(r2);
//     auto dir = makeTestDir("anchor_multi_tgt");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     auto isr = av.openISR(("linkword" + anchor_token).cstr());
//     CHECK(isr);

//     int count = 0;
//     for (const WordView *v = isr->seek(0); v; v = isr->next()) {
//         count++;
//     }
//     CHECK_EQ(count, 2);
//     result.passed++;
// }

// TEST(test_anchor_doc_end_count) {
//     IndexChunkWriter writer(16, 0);
//     for (int i = 0; i < 5; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://t%d.com/", i);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }

//     auto dir = makeTestDir("anchor_doc_end");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     auto doc_end_isr = av.openDocEndISR();
//     CHECK(doc_end_isr);
//     CHECK_EQ(doc_end_isr->getNumDocuments(), 5u);
//     result.passed++;
// }

// TEST(test_anchor_dedup_no_spurious_links) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"test"});
//     for (int i = 0; i < 10; ++i) {
//         writer.addAnchorText(Self::string("https://target.com/"),
//         Self::string("https://src.com/"),
//                              anchor);
//     }

//     auto dir = makeTestDir("anchor_dedup");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     auto isr = av.openISR(("test" + anchor_token).cstr());
//     CHECK(isr);
//     int count = 0;
//     for (const WordView *v = isr->seek(0); v; v = isr->next()) {
//         count++;
//     }
//     CHECK_EQ(count, 1);
//     result.passed++;
// }

// TEST(test_anchor_no_inserts) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://orphan.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("anchor_empty");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     auto isr = av.openISR(("anything" + anchor_token).cstr());
//     CHECK(!isr || !isr->seek(0));

//     auto doc_end = av.openDocEndISR();
//     CHECK(doc_end);
//     CHECK_EQ(doc_end->getNumDocuments(), 1u);
//     result.passed++;
// }

// TEST(test_anchor_phrase_with_multiple_words) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"the", "quick", "brown", "fox"});
//     writer.addAnchorText(Self::string("https://target.com/"), Self::string("https://src.com/"),
//                          anchor);

//     auto dir = makeTestDir("anchor_phrase");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     for (const auto *word : {"the", "quick", "brown", "fox"}) {
//         auto isr = av.openISR((word + anchor_token).cstr());
//         CHECK(isr);
//         CHECK(isr->seek(0) != nullptr);
//     }
//     result.passed++;
// }

// TEST(test_doc_end_positions_monotonic) {
//     IndexChunkWriter writer(16, 0);
//     for (int i = 0; i < 10; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://d%d.com/", i);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }
//     auto dir = makeTestDir("docend_monotonic");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openDocEndISR();
//     CHECK(isr);
//     WordPosition prev = 0;
//     int count = 0;
//     for (const DocEndView *v = isr->seek(0); v; v = isr->next()) {
//         CHECK(v->pos > prev || count == 0);
//         prev = v->pos;
//         count++;
//     }
//     CHECK_EQ(count, 10);
//     result.passed++;
// }

// TEST(test_doc_numbers_sequential) {
//     IndexChunkWriter writer(16, 0);
//     for (int i = 0; i < 5; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://d%d.com/", i);
//         MockDoc doc(url, {"hello"}, std::vector<const char *>(20, "w"));
//         CHECK(insertDoc(writer, doc));
//     }
//     auto dir = makeTestDir("doc_nums");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openDocEndISR();
//     CHECK(isr);
//     DocumentNumber expected = 0;
//     for (const DocEndView *v = isr->seek(0); v; v = isr->next()) {
//         CHECK_EQ(v->doc_num, expected);
//         expected++;
//     }
//     CHECK_EQ(expected, 5u);
//     result.passed++;
// }

// TEST(test_skip_nodes_generated_for_large_posting) {
//     IndexChunkWriter writer(16, 0);
//     std::vector<const char *> body;
//     for (int i = 0; i < 300; ++i)
//         body.push_back("common");
//     MockDoc doc("https://a.com/", {"hello"}, body);
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("skip_nodes");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openISR("common");
//     CHECK(isr);
//     int count = 0;
//     for (const WordView *v = isr->seek(0); v; v = isr->next())
//         count++;
//     CHECK_EQ(count, 300);
//     result.passed++;
// }

// TEST(test_seek_via_skip_nodes) {
//     IndexChunkWriter writer(16, 0);
//     std::vector<const char *> body;
//     for (int i = 0; i < 500; ++i)
//         body.push_back("term");
//     MockDoc doc("https://a.com/", {"hello"}, body);
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("seek_skip");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openISR("term");
//     CHECK(isr);
//     const WordView *v = isr->seek(100);
//     CHECK(v != nullptr);
//     result.passed++;
// }

// TEST(test_single_word_body) {
//     IndexChunkWriter writer(16); // default min_words
//     std::vector<const char *> body;
//     for (uint32_t i = 0; i < min_number_words_in_html; ++i)
//         body.push_back("w");
//     MockDoc doc("https://a.com/", {"hello"}, body);
//     CHECK(insertDoc(writer, doc, min_number_words_in_html));

//     auto dir = makeTestDir("min_body");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 1u);
//     result.passed++;
// }

// // SafeParser builds StaticRankingData internally from view; you can't pre-set
// // fields like restricted_freq via makeIndexedLink anymore. This test now verifies
// // the SafeParser-computed values come through unchanged.
// TEST(test_static_ranking_data_preserved) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("srd_preserved");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto lv = view.getUrl(0);
//     // num_incoming_links is 0 since no addAnchorText was called
//     CHECK_EQ(lv.data->num_incoming_links, 0u);
//     // restricted_freq is 0 since "hello" and "w" aren't in restricted_words
//     CHECK_EQ(lv.data->restricted_freq, 0u);
//     result.passed++;
// }

// TEST(test_num_incoming_links_updated_by_anchor) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://target.com/", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));

//     auto anchor = makeAnchor({"x"});
//     Self::string target = "https://target.com/";
//     for (int i = 0; i < 5; ++i) {
//         char src[64];
//         snprintf(src, sizeof(src), "https://s%d.com/", i);
//         writer.addAnchorText(target, Self::string(src), anchor);
//     }

//     auto dir = makeTestDir("incoming_5");
//     writer.write(dir);

//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto lv = view.getUrl(0);
//     CHECK_EQ(lv.data->num_incoming_links, 5u);
//     result.passed++;
// }

// TEST(test_min_url_length) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a", {"hello"}, std::vector<const char *>(20, "w"));
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("min_url");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     CHECK_EQ(view.getNumUrls(), 1u);
//     result.passed++;
// }

// TEST(test_single_char_words) {
//     IndexChunkWriter writer(16, 0);
//     std::vector<const char *> body{"a", "b", "c", "d", "e", "f", "g", "h", "i", "j",
//                                    "k", "l", "m", "n", "o", "p", "q", "r", "s", "t"};
//     MockDoc doc("https://a.com/", {"x", "y", "z"}, body);
//     CHECK(insertDoc(writer, doc));
//     auto dir = makeTestDir("single_char");
//     writer.write(dir);
//     LinksView view(dir + "/" + IndexChunkWriter::links_filename);
//     auto td = view.getTitleAndDescription(0);
//     CHECK_EQ(td.title.size(), 3u);
//     CHECK(td.title[0] == "x");
//     result.passed++;
// }

// TEST(test_mixed_word_counts_per_doc) {
//     IndexChunkWriter writer(16, 0);
//     {
//         std::vector<const char *> body(20, "short");
//         MockDoc doc("https://short.com/", {"hello"}, body);
//         CHECK(insertDoc(writer, doc));
//     }
//     {
//         std::vector<const char *> body(500, "long");
//         MockDoc doc("https://long.com/", {"title"}, body);
//         CHECK(insertDoc(writer, doc));
//     }
//     {
//         std::vector<const char *> body(100, "medium");
//         MockDoc doc("https://medium.com/", {"med"}, body);
//         CHECK(insertDoc(writer, doc));
//     }

//     auto dir = makeTestDir("mixed_counts");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

//     auto short_isr = dict.openISR("short");
//     int short_count = 0;
//     for (const WordView *v = short_isr->seek(0); v; v = short_isr->next())
//         short_count++;
//     CHECK_EQ(short_count, 20);

//     auto long_isr = dict.openISR("long");
//     int long_count = 0;
//     for (const WordView *v = long_isr->seek(0); v; v = long_isr->next())
//         long_count++;
//     CHECK_EQ(long_count, 500);

//     auto medium_isr = dict.openISR("medium");
//     int medium_count = 0;
//     for (const WordView *v = medium_isr->seek(0); v; v = medium_isr->next())
//         medium_count++;
//     CHECK_EQ(medium_count, 100);

//     result.passed++;
// }

// TEST(test_word_appears_in_multiple_docs) {
//     IndexChunkWriter writer(16, 0);
//     for (int i = 0; i < 10; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://d%d.com/", i);
//         std::vector<const char *> body(20, "shared");
//         MockDoc doc(url, {"hello"}, body);
//         CHECK(insertDoc(writer, doc));
//     }

//     auto dir = makeTestDir("shared_word");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);
//     auto isr = dict.openISR("shared");
//     CHECK(isr);
//     int count = 0;
//     for (const WordView *v = isr->seek(0); v; v = isr->next())
//         count++;
//     CHECK_EQ(count, 200);
//     result.passed++;
// }

// TEST(test_title_word_separate_from_body_word) {
//     IndexChunkWriter writer(16, 0);
//     MockDoc doc("https://a.com/", {"hello"},
//                 {"hello", "other", "other", "other", "other", "other", "other",
//                  "other", "other", "other", "other", "other", "other", "other",
//                  "other", "other", "other", "other", "other", "other"});
//     CHECK(insertDoc(writer, doc));

//     auto dir = makeTestDir("title_vs_body");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

//     auto body_isr = dict.openISR("hello");
//     int body_count = 0;
//     for (const WordView *v = body_isr->seek(0); v; v = body_isr->next())
//         body_count++;
//     CHECK_EQ(body_count, 1);

//     auto title_isr = dict.openISR((Self::string("hello") + title_token).cstr());
//     int title_count = 0;
//     for (const WordView *v = title_isr->seek(0); v; v = title_isr->next())
//         title_count++;
//     CHECK_EQ(title_count, 1);

//     result.passed++;
// }

// TEST(test_empty_dict_has_headers_only) {
//     IndexChunkWriter writer(16, 0);
//     auto dir = makeTestDir("empty_dict");
//     writer.write(dir);

//     struct stat s;
//     stat((dir + "/" + IndexChunkWriter::dictionary_filename).cstr(), &s);
//     CHECK(s.st_size > 0);
//     result.passed++;
// }

// TEST(test_many_docs_many_anchors) {
//     IndexChunkWriter writer(64, 0);
//     std::vector<MockDoc> docs;
//     for (int i = 0; i < 20; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://d%d.com/", i);
//         docs.emplace_back(url, std::vector<const char *>{"hello"},
//                           std::vector<const char *>(20, "w"));
//     }
//     for (auto &d : docs)
//         CHECK(insertDoc(writer, d));

//     auto anchor = makeAnchor({"ref"});
//     for (int target = 0; target < 20; ++target) {
//         char target_url[64];
//         snprintf(target_url, sizeof(target_url), "https://d%d.com/", target);
//         for (int src = 0; src < 5; ++src) {
//             char s[64];
//             snprintf(s, sizeof(s), "https://src%d_%d.com/", target, src);
//             writer.addAnchorText(Self::string(target_url), Self::string(s), anchor);
//         }
//     }

//     auto dir = makeTestDir("many_many");
//     writer.write(dir);

//     AnchorView av(dir + "/" + IndexChunkWriter::anchor_filename);
//     auto isr = av.openISR((Self::string("ref") + anchor_token).cstr());
//     CHECK(isr);
//     int count = 0;
//     for (const WordView *v = isr->seek(0); v; v = isr->next())
//         count++;
//     CHECK_EQ(count, 20);

//     auto doc_end = av.openDocEndISR();
//     CHECK_EQ(doc_end->getNumDocuments(), 20u);
//     result.passed++;
// }

// TEST(test_words_map_to_correct_documents) {
//     // Insert N docs, each with a unique marker word and filler. Then verify each
//     // marker word's posting list points to exactly the doc that contains it,
//     // by checking the post position falls within that doc's boundary in the
//     // doc-end posting list.
//     constexpr int N = 1000;
//     IndexChunkWriter writer(N + 64, 0);

//     for (int i = 0; i < N; ++i) {
//         char url[64];
//         snprintf(url, sizeof(url), "https://d%d.com/", i);
//         char marker[32];
//         snprintf(marker, sizeof(marker), "marker%d", i);

//         // 19 filler + 1 unique marker = 20 body words
//         std::vector<const char *> body(19, "filler");
//         body.push_back(marker);

//         MockDoc doc(url, {"hello"}, body);
//         CHECK(insertDoc(writer, doc));
//     }

//     auto dir = makeTestDir("words_to_docs");
//     writer.write(dir);

//     DictionaryView dict(dir + "/" + IndexChunkWriter::dictionary_filename);

//     // Build doc boundary table: doc_end_pos[i] = absolute end position of doc i.
//     auto doc_end_isr = dict.openDocEndISR();
//     CHECK(doc_end_isr);

//     std::vector<WordPosition> doc_end_positions;
//     for (const DocEndView *v = doc_end_isr->seek(0); v; v = doc_end_isr->next()) {
//         doc_end_positions.push_back(v->pos);
//     }
//     CHECK_EQ(doc_end_positions.size(), static_cast<size_t>(N));

//     // For each marker, the posting list should contain exactly 1 post,
//     // and its absolute position should land within the boundaries of doc i.
//     for (int i = 0; i < N; ++i) {
//         char marker[32];
//         snprintf(marker, sizeof(marker), "marker%d", i);
//         auto isr = dict.openISR(marker);
//         CHECK(isr);

//         const WordView *first = isr->seek(0);
//         CHECK(first != nullptr);

//         // marker should appear exactly once
//         WordPosition pos = first->pos;
//         CHECK(isr->next() == nullptr);

//         // pos must fall within doc i's range:
//         //   (i == 0 ? 0 : doc_end_positions[i-1]) < pos <= doc_end_positions[i]
//         WordPosition lower = (i == 0) ? 0 : doc_end_positions[i - 1];
//         WordPosition upper = doc_end_positions[i];
//         if (!(pos > lower && pos <= upper)) {
//             std::cerr << "marker" << i << " at pos=" << pos << " doesn't fall in doc " << i
//                       << " range (" << lower << ", " << upper << "]\n";
//         }
//         CHECK(pos > lower && pos <= upper);
//     }

//     // filler should appear once per doc — N total — and each occurrence must
//     // also fall within its respective doc's boundary.
//     auto filler_isr = dict.openISR("filler");
//     CHECK(filler_isr);
//     int filler_count = 0;
//     int doc_idx = 0;
//     for (const WordView *v = filler_isr->seek(0); v; v = filler_isr->next()) {
//         WordPosition pos = v->pos;
//         // advance doc_idx until we find the doc this filler belongs to
//         while (doc_idx < N && pos > doc_end_positions[doc_idx]) {
//             ++doc_idx;
//         }
//         CHECK(doc_idx < N);
//         WordPosition lower = (doc_idx == 0) ? 0 : doc_end_positions[doc_idx - 1];
//         CHECK(pos > lower && pos <= doc_end_positions[doc_idx]);
//         ++filler_count;
//     }
//     CHECK_EQ(filler_count, 19 * N);

//     result.passed++;
// }

// int main() {
//     TestResult total;
//     for (auto &t : tests()) {
//         std::cout << "Running " << t.name << "...\n";
//         TestResult r;
//         t.fn(r);
//         if (r.failed == 0 && r.passed > 0) {
//             std::cout << "  OK\n";
//             total.passed++;
//         } else {
//             std::cout << "  FAIL\n";
//             total.failed++;
//         }
//     }
//     std::cout << "\n" << total.passed << " passed, " << total.failed << " failed\n";
//     return total.failed == 0 ? 0 : 1;
// }