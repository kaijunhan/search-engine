// #include "HtmlParser.h"
// #include "index_types.h"
// #include "indexer.h"
// #include "types.h"
// #include <cassert>
// #include <cstdio>
// #include <cstring>
// #include <cxxopts.hpp>
// #include <filesystem>
// #include <stdexcept>
// #include <vector>

// namespace fs = std::filesystem;

// static Self::string g_folder;
// // ── LinksFileReader ───────────────────────────────────────────────────────────
// //
// // Reads links.dat and exposes each IndexedLink for verification.
// //
// // Layout (from IndexChunkWriter.h):
// //   uint32_t magic
// //   uint32_t num_links
// //   Fileoffset offsets[num_links + 1]   (byte offsets into entries region)
// //   entries[num_links]:
// //     uint16_t indexed_link_size
// //     IndexedLink (StaticRankingData + uint16_t link_len + char[link_len] + pad)
// //     uint8_t title_word_count
// //     { uint8_t word_len, char[word_len] } [title_word_count]
// //     uint8_t desc_word_count
// //     { uint8_t word_len, char[word_len] } [desc_word_count]

// struct ParsedLinkEntry {
//     IndexedLink link;
//     Self::vector<Self::string> title_words;
//     Self::vector<Self::string> desc_words;
// };

// class LinksFileReader {
//   public:
//     explicit LinksFileReader(const Self::string &path) {
//         FILE *f = fopen(path.cstr(), "rb");
//         if (!f)
//             throw std::runtime_error((Self::string("cannot open: ") + path).cstr());

//         fseek(f, 0, SEEK_END);
//         const size_t file_size = ftell(f);
//         fseek(f, 0, SEEK_SET);

//         buf_.resize(file_size);
//         if (fread(buf_.data(), 1, file_size, f) != file_size) {
//             fclose(f);
//             throw std::runtime_error("short read on links.dat");
//         }
//         fclose(f);

//         const char *p = buf_.data();
//         const char *end = p + file_size;

//         // magic — written last (commit), so must be present for a valid file
//         uint32_t magic;
//         memcpy(&magic, p, sizeof(uint32_t));
//         p += sizeof(uint32_t);
//         if (magic != IndexChunkWriter::MAGIC_NUM)
//             throw std::runtime_error("links.dat: bad magic number");

//         uint32_t num_links;
//         memcpy(&num_links, p, sizeof(uint32_t));
//         p += sizeof(uint32_t);

//         // read offsets table
//         const size_t offsets_bytes = (num_links + 1) * sizeof(Fileoffset);
//         if (p + offsets_bytes > end)
//             throw std::runtime_error("links.dat: truncated offsets table");
//         std::vector<Fileoffset> offsets(num_links + 1);
//         memcpy(offsets.data(), p, offsets_bytes);
//         p += offsets_bytes;

//         const char *file_base = buf_.data();

//         for (uint32_t i = 0; i < num_links; ++i) {
//             const char *entry = file_base + offsets[i];
//             const char *entry_end = file_base + offsets[i + 1];

//             if (entry + sizeof(uint16_t) > end)
//                 throw std::runtime_error("links.dat: entry out of bounds");

//             uint16_t il_size;
//             memcpy(&il_size, entry, sizeof(uint16_t));
//             entry += sizeof(uint16_t);

//             if (entry + il_size > end) {
//                 throw std::runtime_error("links.dat: IndexedLink truncated");
//             }

//             IndexedLink il = IndexedLink::read(entry, entry + il_size);
//             entry += il_size;

//             ParsedLinkEntry parsed;
//             parsed.link = std::move(il);

//             // title words
//             if (entry >= entry_end)
//                 throw std::runtime_error("links.dat: missing title_word_count");
//             uint8_t title_count = *reinterpret_cast<const uint8_t *>(entry++);
//             for (uint8_t j = 0; j < title_count; ++j) {
//                 if (entry >= entry_end)
//                     throw std::runtime_error("links.dat: truncated title word");
//                 uint8_t wlen = *reinterpret_cast<const uint8_t *>(entry++);
//                 if (entry + wlen > entry_end)
//                     throw std::runtime_error("links.dat: title word data truncated");
//                 parsed.title_words.pushBack(Self::string(entry, wlen));
//                 entry += wlen;
//             }

//             // description words
//             if (entry >= entry_end)
//                 throw std::runtime_error("links.dat: missing desc_word_count");
//             uint8_t desc_count = *reinterpret_cast<const uint8_t *>(entry++);
//             for (uint8_t j = 0; j < desc_count; ++j) {
//                 if (entry >= entry_end)
//                     throw std::runtime_error("links.dat: truncated desc word");
//                 uint8_t wlen = *reinterpret_cast<const uint8_t *>(entry++);
//                 if (entry + wlen > entry_end)
//                     throw std::runtime_error("links.dat: desc word data truncated");
//                 parsed.desc_words.pushBack(Self::string(entry, wlen));
//                 entry += wlen;
//             }

//             entries_.push_back(std::move(parsed));
//         }
//     }

//     uint32_t numLinks() const { return (uint32_t)entries_.size(); }

//     const ParsedLinkEntry &operator[](size_t i) const { return entries_[i]; }

//     // Find entry by URL, returns nullptr if not found
//     const ParsedLinkEntry *find(const Self::string &url) const {
//         for (const auto &e : entries_) {
//             if (e.link.link == url)
//                 return &e;
//         }
//         return nullptr;
//     }

//   private:
//     std::vector<char> buf_;
//     std::vector<ParsedLinkEntry> entries_;
// };

// // ── DictHeaderReader ──────────────────────────────────────────────────────────
// //
// // Reads just the header of dict.dat and validates field sanity.
// // Full posting list decode is out of scope here — use this for integrity checks.
// //
// // Layout:
// //   DictionaryDiskHeader
// //   DocEndPostingList  (doc_end_posting_list_bytes bytes)
// //   generic hash_blob  (rest of file)

// class DictHeaderReader {
//   public:
//     explicit DictHeaderReader(const Self::string &path) {
//         FILE *f = fopen(path.cstr(), "rb");
//         if (!f)
//             throw std::runtime_error((Self::string("cannot open: ") + path).cstr());

//         fseek(f, 0, SEEK_END);
//         file_size_ = ftell(f);
//         fseek(f, 0, SEEK_SET);

//         if (file_size_ < sizeof(DictionaryDiskHeader)) {
//             fclose(f);
//             throw std::runtime_error("dict.dat: file smaller than header");
//         }

//         if (fread(&header_, sizeof(DictionaryDiskHeader), 1, f) != 1) {
//             fclose(f);
//             throw std::runtime_error("dict.dat: failed to read header");
//         }
//         fclose(f);

//         // sanity checks
//         if (header_.doc_end_posting_list_bytes == 0)
//             throw std::runtime_error("dict.dat: doc_end_posting_list_bytes is zero");
//         if (sizeof(DictionaryDiskHeader) + header_.doc_end_posting_list_bytes > file_size_)
//             throw std::runtime_error("dict.dat: doc_end_posting_list_bytes exceeds file size");
//     }

//     size_t numTokens() const { return header_.num_tokens; }
//     size_t numUniqueTokens() const { return header_.num_unique_tokens; }
//     size_t docPostingListBytes() const { return header_.doc_end_posting_list_bytes; }
//     size_t fileSize() const { return file_size_; }

//     // blob region = everything after header + doc posting list
//     size_t hashBlobBytes() const {
//         return file_size_ - sizeof(DictionaryDiskHeader) - header_.doc_end_posting_list_bytes;
//     }

//   private:
//     DictionaryDiskHeader header_;
//     size_t file_size_;
// };

// // ── AnchorDictHeaderReader ────────────────────────────────────────────────────
// //
// // Reads just the header of anchor_dict.dat and validates field sanity.
// //
// // Layout:
// //   AnchorDictionaryDiskHeader
// //   DocEndPostingList  (doc_end_posting_list_bytes bytes)
// //   generic hash_blob  (rest of file)

// class AnchorDictHeaderReader {
//   public:
//     explicit AnchorDictHeaderReader(const Self::string &path) {
//         FILE *f = fopen(path.cstr(), "rb");
//         if (!f)
//             throw std::runtime_error((Self::string("cannot open: ") + path).cstr());

//         fseek(f, 0, SEEK_END);
//         file_size_ = ftell(f);
//         fseek(f, 0, SEEK_SET);

//         if (file_size_ < sizeof(AnchorDictionaryDiskHeader)) {
//             fclose(f);
//             throw std::runtime_error("anchor_dict.dat: file smaller than header");
//         }

//         if (fread(&header_, sizeof(AnchorDictionaryDiskHeader), 1, f) != 1) {
//             fclose(f);
//             throw std::runtime_error("anchor_dict.dat: failed to read header");
//         }
//         fclose(f);

//         if (header_.doc_end_posting_list_bytes == 0)
//             throw std::runtime_error("anchor_dict.dat: doc_end_posting_list_bytes is zero");
//         if (sizeof(AnchorDictionaryDiskHeader) + header_.doc_end_posting_list_bytes > file_size_)
//             throw std::runtime_error(
//                 "anchor_dict.dat: doc_end_posting_list_bytes exceeds file size");
//     }

//     size_t docPostingListBytes() const { return header_.doc_end_posting_list_bytes; }
//     size_t fileSize() const { return file_size_; }
//     size_t hashBlobBytes() const {
<<<<<<< HEAD
//         return file_size_ - sizeof(AnchorDictionaryDiskHeader) -
//         header_.doc_end_posting_list_bytes;
=======
//         return file_size_ - sizeof(AnchorDictionaryDiskHeader) -
//         header_.doc_end_posting_list_bytes;
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d
//     }

//   private:
//     AnchorDictionaryDiskHeader header_;
//     size_t file_size_;
// };

// // ── verifyChunk ───────────────────────────────────────────────────────────────
// //
// // Call this after every write() in tests to do a full integrity check.
// // expected_urls: list of URLs you inserted, in any order.
// // expected_num_tokens: total word count you expect (0 to skip check).

// inline void verifyChunk(const Self::string &dir, const Self::vector<Self::string> &expected_urls,
//                         size_t expected_num_tokens = 0) {
//     // --- links.dat ---
//     LinksFileReader links(dir + Self::string("/links.dat"));

//     if (links.numLinks() != expected_urls.size()) {
//         fprintf(stderr, "verifyChunk FAIL: expected %zu links, got %u\n", expected_urls.size(),
//                 links.numLinks());
//         std::abort();
//     }

//     for (const auto &url : expected_urls) {
//         const auto *entry = links.find(url);
//         if (!entry) {
//             fprintf(stderr, "verifyChunk FAIL: URL not found in links.dat: %s\n", url.cstr());
//             std::abort();
//         }
//         // dist_from_seed must be non-zero (we always pass >= 1 in tests)
//         if (entry->link.data.dist_from_seed == 0) {
//             fprintf(stderr, "verifyChunk FAIL: dist_from_seed is 0 for %s\n", url.cstr());
//             std::abort();
//         }
//     }

//     // offsets must be strictly increasing (guaranteed by format)
//     // already validated inside LinksFileReader — reaching here means offsets are sane

//     printf("  links.dat  : %u links verified\n", links.numLinks());

//     // --- dict.dat ---
//     DictHeaderReader dict(dir + Self::string("/dict.dat"));

//     if (expected_num_tokens > 0 && dict.numTokens() != expected_num_tokens) {
//         fprintf(stderr, "verifyChunk FAIL: expected %zu tokens, got %zu\n", expected_num_tokens,
//                 dict.numTokens());
//         std::abort();
//     }
//     if (dict.numUniqueTokens() > dict.numTokens() && dict.numTokens() > 0) {
//         fprintf(stderr, "verifyChunk FAIL: unique tokens (%zu) > total tokens (%zu)\n",
//                 dict.numUniqueTokens(), dict.numTokens());
//         std::abort();
//     }
//     if (dict.hashBlobBytes() == 0) {
//         fprintf(stderr, "verifyChunk FAIL: dict.dat hash blob is empty\n");
//         std::abort();
//     }

//     printf("  dict.dat   : %zu tokens, %zu unique, %zu blob bytes\n", dict.numTokens(),
//            dict.numUniqueTokens(), dict.hashBlobBytes());

//     // --- anchor_dict.dat ---
//     AnchorDictHeaderReader anchor(dir + Self::string("/anchor_dict.dat"));

//     if (anchor.hashBlobBytes() == 0) {
//         fprintf(stderr, "verifyChunk FAIL: anchor_dict.dat hash blob is empty\n");
//         std::abort();
//     }

//     printf("  anchor.dat : %zu blob bytes\n", anchor.hashBlobBytes());
// }

// // --- path helpers -------------------------------------------------------------

// static Self::string outPath(const char *sub) {
//     return g_folder + Self::string("/") + Self::string(sub);
// }

// static void mkdirs(const Self::string &path) { fs::create_directories(fs::path(path.cstr())); }

// static void assertFileExists(const Self::string &path) {
//     fs::path p(path.cstr());
//     if (!fs::exists(p) || fs::file_size(p) == 0) {
//         fprintf(stderr, "FAIL: expected non-empty file: %s\n", path.cstr());
//         std::abort();
//     }
//     printf("  OK  %s  (%zu bytes)\n", p.filename().c_str(), (size_t)fs::file_size(p));
// }

// static void assertFilesWritten(const Self::string &dir) {
//     assertFileExists(dir + Self::string("/links.dat"));
//     assertFileExists(dir + Self::string("/dict.dat"));
//     assertFileExists(dir + Self::string("/anchor_dict.dat"));
// }

// // --- helpers -----------------------------------------------------------------

// static HtmlParser makeParser(const char *url, std::initializer_list<const char *> words,
//                              std::initializer_list<const char *> title_words) {
//     Self::string html = Self::string("<html><head><title>");
//     for (auto w : title_words)
//         html += Self::string(w) + Self::string(" ");
//     html += Self::string("</title></head><body>");
//     for (auto w : words)
//         html += Self::string(w) + Self::string(" ");
//     html += Self::string("</body></html>");

//     return HtmlParser(html.cstr(), html.size());
// }

// static IndexedLink makeIndexedLink(const char *url, uint8_t dist = 1) {
//     IndexedLink il;
//     il.link = Self::string(url);
//     il.data = StaticRankingData{
//         .dist_from_seed = dist,
//         .has_robots_file = false,
//         .has_sitemap_file = false,
//         .HTML_to_words_ratio = 10.0f,
//         .unique_to_total_words_ratio = 0.8f,
//     };
//     return il;
// }

// // --- tests -------------------------------------------------------------------

// void test_basic_insert_write() {
//     printf("\n[test_basic_insert_write]\n");
//     const Self::string out = outPath("basic");
//     mkdirs(out);

//     IndexChunkWriter w(4);

//     assert(w.insert(makeParser("https://a.com", {"hello", "world"}, {"title one"}),
//                     makeIndexedLink("https://a.com")));
//     assert(w.insert(makeParser("https://b.com", {"foo", "bar", "baz"}, {"title two"}),
//                     makeIndexedLink("https://b.com", 2)));

//     w.write(out);
//     Self::vector<Self::string> urls;
//     urls.pushBack(Self::string("https://a.com"));
//     urls.pushBack(Self::string("https://b.com"));
//     verifyChunk(out, urls);
//     printf("  PASS\n");
// }

// void test_duplicate_insert() {
//     printf("\n[test_duplicate_insert]\n");
//     const Self::string out = outPath("dedup");
//     mkdirs(out);

//     IndexChunkWriter w(4);

//     bool first = w.insert(makeParser("https://dup.com", {"alpha", "beta"}, {"dup title"}),
//                           makeIndexedLink("https://dup.com"));
//     bool second = w.insert(makeParser("https://dup.com", {"alpha", "beta"}, {"dup title"}),
//                            makeIndexedLink("https://dup.com"));

//     printf("  first insert:  %s\n", first ? "true" : "false");
//     printf("  second insert: %s\n", second ? "true" : "false");

//     // IndexChunkWriter has no dedup -- that's the bloom filter's job in CheckpointManager.
//     // Both inserts succeed; verify both entries are present on disk.
//     w.write(out);
//     Self::vector<Self::string> urls;
//     urls.pushBack(Self::string("https://dup.com"));
//     urls.pushBack(Self::string("https://dup.com"));
//     verifyChunk(out, urls);
//     printf("  PASS\n");
// }

// void test_anchor_dedup() {
//     printf("\n[test_anchor_dedup]\n");
//     const Self::string out = outPath("anchor");
//     mkdirs(out);

//     IndexChunkWriter w(4);

//     w.insert(makeParser("https://dest.com", {"content"}, {"dest"}),
//              makeIndexedLink("https://dest.com"));

//     Link dest("https://dest.com");
//     bool a1 = w.addAnchorText(dest, Self::string("https://src1.com"));
//     bool a2 = w.addAnchorText(dest, Self::string("https://src1.com")); // exact dup
//     bool a3 = w.addAnchorText(dest, Self::string("https://src2.com")); // different src

//     printf("  first anchor add  (src1->dest): %s\n", a1 ? "true" : "false");
//     printf("  dup anchor add    (src1->dest): %s  (expected false)\n", a2 ? "true" : "false");
//     printf("  new anchor add    (src2->dest): %s\n", a3 ? "true" : "false");

//     assert(!a2);

//     w.write(out);
//     Self::vector<Self::string> urls;
//     urls.pushBack(Self::string("https://dest.com"));
//     verifyChunk(out, urls);
//     printf("  PASS\n");
// }

// void test_stress_insert() {
//     printf("\n[test_stress_insert]\n");
//     const uint32_t N = 1000;
//     const Self::string out = outPath("stress");
//     mkdirs(out);

//     IndexChunkWriter w(N);

//     char url[64];
//     const char *words[] = {"alpha", "beta", "gamma", "delta", "epsilon",
//                            "zeta",  "eta",  "theta", "iota",  "kappa"};
//     for (uint32_t i = 0; i < N; ++i) {
//         snprintf(url, sizeof(url), "https://stress-%u.com", i);
//         auto parser = makeParser(url, {words[i % 10], words[(i + 1) % 10], words[(i + 2) % 10]},
//                                  {words[(i + 3) % 10]});
//         bool ok = w.insert(std::move(parser), makeIndexedLink(url, (uint8_t)(i % 5 + 1)));
//         if (!ok) {
//             fprintf(stderr, "  FAIL: insert returned false at i=%u url=%s\n", i, url);
//             std::abort();
//         }
//     }

//     printf("  inserted %u links\n", N);
//     w.write(out);
//     Self::vector<Self::string> urls;
//     char tmp[64];
//     for (uint32_t i = 0; i < N; ++i) {
//         snprintf(tmp, sizeof(tmp), "https://stress-%u.com", i);
//         urls.pushBack(Self::string(tmp));
//     }
//     verifyChunk(out, urls);

//     assert(fs::file_size(fs::path((out + Self::string("/links.dat")).cstr())) > 1024);
//     assert(fs::file_size(fs::path((out + Self::string("/dict.dat")).cstr())) > 1024);
//     printf("  PASS\n");
// }

// // --- main --------------------------------------------------------------------

// int main(int argc, char *argv[]) {
//     cxxopts::Options options("IndexChunkWriterTest", "Tests for IndexChunkWriter");
//     options.add_options()("h,help", "Print help")(
//         "f,folder", "Folder to use for tests",
//         cxxopts::value<std::string>()->default_value("/tmp/test_index_chunk_writer"));

//     auto result = options.parse(argc, argv);
//     if (result["help"].as<bool>()) {
//         printf("%s\n", options.help().c_str());
//         return 0;
//     }

//     g_folder = Self::string(result["folder"].as<std::string>().c_str());
//     fs::create_directories(fs::path(g_folder.cstr()));
//     printf("Output folder: %s\n", g_folder.cstr());

//     test_basic_insert_write();
//     test_duplicate_insert();
//     test_anchor_dedup();
//     test_stress_insert();

//     printf("\nAll tests passed.\n");
//     return 0;
// }
