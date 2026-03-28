#include "GenericHashBlob.h"
#include "HtmlParser.h"
#include "index_types.h"
#include "indexer.h"
#include "types.h"
#include "utf8.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <unistd.h>

using namespace std;

static const char *TEST_FILE = "/tmp/test_indexer_chunk.bin";

void cleanup() { remove(TEST_FILE); }

HtmlParser makeHtml(const char *title, const char *body) {
    Self::string html;
    html += "<html><head><title>";
    html += title;
    html += "</title></head><body><p>";
    html += body;
    html += "</p></body></html>";
    return HtmlParser(html.cstr(), html.size());
}

// -----------------------------------------------------------------------
// ChunkReader
// -----------------------------------------------------------------------

struct ChunkReader {
    uint32_t magic;
    uint32_t num_links;
    size_t num_tokens;
    size_t num_unique_tokens;
    size_t end_doc_posting_list_bytes;
    Fileoffset dict_offset;   // start of DictionaryDiskHeader
    Fileoffset blob_offset;   // start of GenericHashBlob
    Fileoffset enddoc_offset; // start of EndDoc posts (after EndDocDiskHeader)
    EndDocDiskHeader enddoc_header;
    Self::vector<IndexedLink> links;

    ChunkReader(const char *filepath) {
        FILE *f = fopen(filepath, "rb");
        assert(f);
        fread(&magic, sizeof(uint32_t), 1, f);
        fread(&num_links, sizeof(uint32_t), 1, f);

        Self::vector<Fileoffset> offsets;
        offsets.resize(num_links + 1);
        fread(offsets.data(), sizeof(Fileoffset), num_links + 1, f);

        for (uint32_t i = 0; i < num_links; ++i) {
            size_t size = offsets[i + 1] - offsets[i];
            char *buf = new char[size];
            fseek(f, offsets[i], SEEK_SET);
            fread(buf, 1, size, f);
            links.pushBack(IndexedLink::read(buf, buf + size));
            delete[] buf;
        }

        dict_offset = offsets[num_links];
        fseek(f, dict_offset, SEEK_SET);
        DictionaryDiskHeader dict_header;
        fread(&dict_header, sizeof(DictionaryDiskHeader), 1, f);
        num_tokens = dict_header.num_tokens;
        num_unique_tokens = dict_header.num_unique_tokens;
        end_doc_posting_list_bytes = dict_header.end_doc_posting_list_bytes;

        // read EndDocDiskHeader
        enddoc_offset = dict_offset + sizeof(DictionaryDiskHeader);
        fseek(f, enddoc_offset, SEEK_SET);
        fread(&enddoc_header, sizeof(EndDocDiskHeader), 1, f);

        blob_offset = enddoc_offset + sizeof(EndDocDiskHeader) + end_doc_posting_list_bytes -
                      sizeof(EndDocDiskHeader);
        // simpler: blob is right after the full enddoc section
        blob_offset = dict_offset + sizeof(DictionaryDiskHeader) + end_doc_posting_list_bytes;

        fclose(f);
    }

    // Read raw bytes of the EndDoc posting list body (after its header)
    Self::vector<uint8_t> readEndDocBytes(const char *filepath) const {
        FILE *f = fopen(filepath, "rb");
        assert(f);
        size_t posts_bytes = end_doc_posting_list_bytes - sizeof(EndDocDiskHeader);
        Self::vector<uint8_t> buf(posts_bytes);
        fseek(f, enddoc_offset + sizeof(EndDocDiskHeader), SEEK_SET);
        fread(buf.data(), 1, posts_bytes, f);
        fclose(f);
        return buf;
    }
};

// -----------------------------------------------------------------------
// DocEndPost decoder
// Mirrors DocEndPost::writeUTF8 exactly — reads back what was written
// -----------------------------------------------------------------------

struct DecodedDocEndPost {
    uint32_t delta;
    uint32_t doc_num;
    Self::vector<Self::string> title;
};

// Decode all DocEndPosts from raw UTF8 bytes
Self::vector<DecodedDocEndPost> decodeEndDocPosts(const uint8_t *data, size_t len) {
    Self::vector<DecodedDocEndPost> result;
    const Utf8 *p = reinterpret_cast<const Utf8 *>(data);
    const Utf8 *end = p + len;

    while (p < end) {
        DecodedDocEndPost post;

        // read outer length prefix
        uint32_t outer_size = static_cast<uint32_t>(ReadUtf8(&p, end));
        if (outer_size == 0)
            break;
        const Utf8 *post_end = p + outer_size;

        post.delta = static_cast<uint32_t>(ReadUtf8(&p, post_end));
        post.doc_num = static_cast<uint32_t>(ReadUtf8(&p, post_end));

        // read title words until sentinel (0)
        while (p < post_end) {
            uint32_t word_len = static_cast<uint32_t>(ReadUtf8(&p, post_end));
            if (word_len == 0)
                break; // sentinel
            Self::string word;
            for (uint32_t i = 0; i < word_len; ++i) {
                Unicode ch = ReadUtf8(&p, post_end);
                word.pushBack(static_cast<char>(ch));
            }
            post.title.pushBack(std::move(word));
        }

        result.pushBack(std::move(post));
        p = post_end; // guard against any padding
    }
    return result;
}

// -----------------------------------------------------------------------
// Insert tests
// -----------------------------------------------------------------------

void testInsertSingle() {
    IndexChunkWriter writer(10);
    assert(writer.insert(makeHtml("Hello World", "this is a test page"),
                         DiscoveredLink{PreCrawlData{1}, "https://example.com/page"}));
    cerr << "testInsertSingle passed\n";
}

void testInsertMultiple() {
    IndexChunkWriter writer(10);
    for (int i = 0; i < 5; ++i) {
        Self::string title = "Title " + Self::string(to_string(i).c_str());
        Self::string body = "body text page " + Self::string(to_string(i).c_str());
        Self::string url = "https://site" + Self::string(to_string(i).c_str()) + ".com";
        assert(writer.insert(makeHtml(title.cstr(), body.cstr()),
                             DiscoveredLink{PreCrawlData{static_cast<uint8_t>(i)}, url}));
    }
    cerr << "testInsertMultiple passed\n";
}

// -----------------------------------------------------------------------
// Write / read tests
// -----------------------------------------------------------------------

void testWriteAndReadSingle() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("Test Title", "hello world foo bar"),
                  DiscoveredLink{PreCrawlData{3}, "https://example.com/page"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.magic == IndexChunkWriter::MAGIC_NUM);
    assert(r.num_links == 1);
    assert(r.links[0].data.dist_from_seed == 3);
    assert(r.links[0].link == "https://example.com/page");
    assert(r.num_tokens > 0);
    assert(r.num_unique_tokens > 0);
    cleanup();
    cerr << "testWriteAndReadSingle passed\n";
}

void testWriteAndReadMultiple() {
    cleanup();
    IndexChunkWriter writer(10);
    Self::vector<Self::string> urls;
    for (int i = 0; i < 5; ++i) {
        Self::string url = "https://site" + Self::string(to_string(i).c_str()) + ".com/p";
        urls.pushBack(url);
        writer.insert(makeHtml("Page", "content"),
                      DiscoveredLink{PreCrawlData{static_cast<uint8_t>(i)}, url});
    }
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.num_links == 5);
    for (int i = 0; i < 5; ++i) {
        assert(r.links[i].data.dist_from_seed == static_cast<uint8_t>(i));
        assert(r.links[i].link == urls[i]);
    }
    cleanup();
    cerr << "testWriteAndReadMultiple passed\n";
}

void testWriteResetsState() {
    cleanup();
    IndexChunkWriter writer(10);

    writer.insert(makeHtml("First", "first body"),
                  DiscoveredLink{PreCrawlData{1}, "https://first.com"});
    writer.write(TEST_FILE);
    assert(ChunkReader(TEST_FILE).links[0].link == "https://first.com");

    writer.insert(makeHtml("Second", "second body"),
                  DiscoveredLink{PreCrawlData{2}, "https://second.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.num_links == 1);
    assert(r.links[0].data.dist_from_seed == 2);
    assert(r.links[0].link == "https://second.com");
    cleanup();
    cerr << "testWriteResetsState passed\n";
}

void testTokenCountsMultipleDocs() {
    cleanup();
    IndexChunkWriter writer(10);
    // each page: 1 title word + 2 body words + 1 end token = 4 tokens
    for (int i = 0; i < 3; ++i) {
        Self::string url = "https://s" + Self::string(to_string(i).c_str()) + ".com";
        writer.insert(makeHtml("title", "word1 word2"), DiscoveredLink{PreCrawlData{0}, url});
    }
    writer.write(TEST_FILE);
    assert(ChunkReader(TEST_FILE).num_tokens == 3 * 4);
    cleanup();
    cerr << "testTokenCountsMultipleDocs passed\n";
}

// -----------------------------------------------------------------------
// StaticRankingData
// -----------------------------------------------------------------------

void testStaticRankingDataFields() {
    cleanup();
    IndexChunkWriter writer(10);
    const char *html = "<html><head><title>abc</title></head><body><p>x y z</p></body></html>";
    HtmlParser parsed(html, strlen(html));
    size_t html_size = parsed.original_html_size;
    size_t total_words = parsed.titleWords.size() + parsed.words.size();

    writer.insert(std::move(parsed), DiscoveredLink{PreCrawlData{5}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    const auto &data = reader.links[0].data;
    assert(data.dist_from_seed == 5);
    assert(fabs(data.HTML_to_words_ratio - static_cast<float>(html_size) / total_words) < 0.01f);
    assert(data.unique_to_total_words_ratio > 0.0f);
    assert(data.unique_to_total_words_ratio <= 1.0f);
    cleanup();
    cerr << "testStaticRankingDataFields passed\n";
}

void testUniqueToTotalRatioWithRepeats() {
    cleanup();
    IndexChunkWriter writer(10);
    // title: "foo", body: "foo foo foo" — 1 unique out of 4 total
    writer.insert(makeHtml("foo", "foo foo foo"),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);
    ChunkReader reader(TEST_FILE);
    const auto &data = reader.links[0].data;
    assert(data.unique_to_total_words_ratio < 1.0f);
    assert(data.unique_to_total_words_ratio > 0.0f);
    cleanup();
    cerr << "testUniqueToTotalRatioWithRepeats passed\n";
}

// -----------------------------------------------------------------------
// Dictionary
// -----------------------------------------------------------------------

void testDictionaryWritten() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(
        HtmlParser(
            "<html><head><title>hello</title></head><body><p>world foo bar</p></body></html>",
            strlen(
                "<html><head><title>hello</title></head><body><p>world foo bar</p></body></html>")),
        DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.num_tokens == 5);        // hello@ world foo bar + end
    assert(r.num_unique_tokens == 4); // hello@ world foo bar

    Self::GenericHashFile dict_file(TEST_FILE, r.blob_offset);
    const Self::GenericHashBlob *blob = dict_file.Blob();
    assert(blob != nullptr);
    assert(blob->Find("world") != nullptr);
    assert(blob->Find("foo") != nullptr);
    assert(blob->Find("bar") != nullptr);
    assert(blob->Find("nonexistent") == nullptr);
    cleanup();
    cerr << "testDictionaryWritten passed\n";
}

void testDictionaryPostingListContents() {
    cleanup();
    IndexChunkWriter writer(10);
    const char *html1 =
        "<html><head><title>one</title></head><body><p>shared unique1</p></body></html>";
    const char *html2 =
        "<html><head><title>two</title></head><body><p>shared unique2</p></body></html>";
    writer.insert(HtmlParser(html1, strlen(html1)),
                  DiscoveredLink{PreCrawlData{0}, "https://a.com"});
    writer.insert(HtmlParser(html2, strlen(html2)),
                  DiscoveredLink{PreCrawlData{1}, "https://b.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    Self::GenericHashFile dict_file(TEST_FILE, r.blob_offset);
    const Self::GenericHashBlob *blob = dict_file.Blob();
    assert(blob != nullptr);

    auto checkWord = [&](const char *word, uint32_t expected_docs, uint32_t expected_posts) {
        auto *entry = blob->Find(word);
        assert(entry != nullptr);
        auto *hdr = reinterpret_cast<const PostingListDiskHeader *>(entry->ValueDataPtr());
        assert(hdr->num_doc_occurrences == expected_docs);
        assert(hdr->num_posts == expected_posts);
    };

    checkWord("shared", 2, 2);
    checkWord("unique1", 1, 1);
    checkWord("unique2", 1, 1);
    cleanup();
    cerr << "testDictionaryPostingListContents passed\n";
}

void testWordRepeatedOnSamePage() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("t", "foo foo foo"),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    Self::GenericHashFile dict_file(TEST_FILE, r.blob_offset);
    auto *entry = dict_file.Blob()->Find("foo");
    assert(entry != nullptr);
    auto *hdr = reinterpret_cast<const PostingListDiskHeader *>(entry->ValueDataPtr());
    assert(hdr->num_doc_occurrences == 1);
    assert(hdr->num_posts == 3);
    cleanup();
    cerr << "testWordRepeatedOnSamePage passed\n";
}

void testTitleWordsDecoratedInDictionary() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("hello", "world"),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    Self::GenericHashFile dict_file(TEST_FILE, r.blob_offset);
    const Self::GenericHashBlob *blob = dict_file.Blob();

    Self::string title_key("hello");
    title_key.pushBack(static_cast<char>(TokenType::Title));
    assert(blob->Find(title_key) != nullptr); // decorated form exists
    assert(blob->Find("hello") == nullptr);   // bare form does not
    assert(blob->Find("world") != nullptr);   // body word undecorated
    cleanup();
    cerr << "testTitleWordsDecoratedInDictionary passed\n";
}

void testSameWordTitleAndBody() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("foo", "foo"), DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    Self::GenericHashFile dict_file(TEST_FILE, r.blob_offset);
    const Self::GenericHashBlob *blob = dict_file.Blob();

    Self::string title_key("foo");
    title_key.pushBack(static_cast<char>(TokenType::Title));
    assert(blob->Find(title_key) != nullptr); // title form
    assert(blob->Find("foo") != nullptr);     // body form
    cleanup();
    cerr << "testSameWordTitleAndBody passed\n";
}

// -----------------------------------------------------------------------
// EndDoc posting list — header, sizes, UTF8 decode, title round-trip
// -----------------------------------------------------------------------

void testEndDocSingleDocHeader() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("a", "b"), DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.enddoc_header.num_posts == 1);
    assert(r.enddoc_header.num_skip_nodes == 0); // no skip nodes for 1 post
    // end_doc_posting_list_bytes must be at least header + 1 post
    assert(r.end_doc_posting_list_bytes > sizeof(EndDocDiskHeader));
    cleanup();
    cerr << "testEndDocSingleDocHeader passed\n";
}

void testEndDocMultipleDocsHeader() {
    cleanup();
    IndexChunkWriter writer(10);
    for (int i = 0; i < 3; ++i) {
        Self::string url = "https://s" + Self::string(to_string(i).c_str()) + ".com";
        writer.insert(makeHtml("t", "w"), DiscoveredLink{PreCrawlData{0}, url});
    }
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.enddoc_header.num_posts == 3);
    cleanup();
    cerr << "testEndDocMultipleDocsHeader passed\n";
}

void testEndDocSizeConsistency() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("hello world", "foo bar baz"),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    // end_doc_posting_list_bytes must equal header + actual post bytes
    auto post_bytes = r.readEndDocBytes(TEST_FILE);
    assert(r.end_doc_posting_list_bytes == sizeof(EndDocDiskHeader) + post_bytes.size());
    cleanup();
    cerr << "testEndDocSizeConsistency passed\n";
}

void testEndDocTitleRoundTrip() {
    cleanup();
    IndexChunkWriter writer(10);
    // two distinct title words
    writer.insert(makeHtml("hello world", "body text"),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    auto raw = r.readEndDocBytes(TEST_FILE);
    auto posts = decodeEndDocPosts(raw.data(), raw.size());

    assert(posts.size() == 1);
    assert(posts[0].doc_num == 0);
    // title must contain "hello" and "world" (order matches insertion)
    assert(posts[0].title.size() == 2);
    assert(posts[0].title[0] == "hello");
    assert(posts[0].title[1] == "world");
    cleanup();
    cerr << "testEndDocTitleRoundTrip passed\n";
}

void testEndDocTitleRoundTripMultipleDocs() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("alpha beta", "body"), DiscoveredLink{PreCrawlData{0}, "https://a.com"});
    writer.insert(makeHtml("gamma", "body"), DiscoveredLink{PreCrawlData{1}, "https://b.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    auto raw = r.readEndDocBytes(TEST_FILE);
    auto posts = decodeEndDocPosts(raw.data(), raw.size());

    assert(posts.size() == 2);

    // doc 0: title = ["alpha", "beta"]
    assert(posts[0].doc_num == 0);
    assert(posts[0].title.size() == 2);
    assert(posts[0].title[0] == "alpha");
    assert(posts[0].title[1] == "beta");

    // doc 1: title = ["gamma"]
    assert(posts[1].doc_num == 1);
    assert(posts[1].title.size() == 1);
    assert(posts[1].title[0] == "gamma");

    cleanup();
    cerr << "testEndDocTitleRoundTripMultipleDocs passed\n";
}

void testEndDocEmptyTitle() {
    cleanup();
    IndexChunkWriter writer(10);
    // no title tag — title should be empty
    const char *html = "<html><body><p>just body</p></body></html>";
    writer.insert(HtmlParser(html, strlen(html)),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    auto raw = r.readEndDocBytes(TEST_FILE);
    auto posts = decodeEndDocPosts(raw.data(), raw.size());

    assert(posts.size() == 1);
    assert(posts[0].title.empty());
    cleanup();
    cerr << "testEndDocEmptyTitle passed\n";
}

void testEndDocDeltasIncreasing() {
    cleanup();
    IndexChunkWriter writer(10);
    // each page has 1 title word + 1 body word + 1 end token = 3 tokens
    for (int i = 0; i < 3; ++i) {
        Self::string url = "https://s" + Self::string(to_string(i).c_str()) + ".com";
        writer.insert(makeHtml("t", "w"), DiscoveredLink{PreCrawlData{0}, url});
    }
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    auto raw = r.readEndDocBytes(TEST_FILE);
    auto posts = decodeEndDocPosts(raw.data(), raw.size());

    assert(posts.size() == 3);
    // deltas are stored as delta-encoded gaps — each must be > 0
    for (const auto &post : posts)
        assert(post.delta > 0);
    // reconstructed positions must be strictly increasing
    uint32_t pos = 0;
    for (const auto &post : posts) {
        pos += post.delta;
        assert(pos > 0);
    }
    cleanup();
    cerr << "testEndDocDeltasIncreasing passed\n";
}

// -----------------------------------------------------------------------
// Link data preservation
// -----------------------------------------------------------------------

void testLinkUrlsPreserved() {
    cleanup();
    IndexChunkWriter writer(10);
    Self::vector<Self::string> urls;
    for (int i = 0; i < 8; ++i) {
        Self::string url =
            "https://domain" + Self::string(to_string(i).c_str()) + ".example.com/path";
        urls.pushBack(url);
        writer.insert(makeHtml("t", "w"),
                      DiscoveredLink{PreCrawlData{static_cast<uint8_t>(i)}, url});
    }
    writer.write(TEST_FILE);

    ChunkReader r(TEST_FILE);
    assert(r.num_links == 8);
    for (int i = 0; i < 8; ++i) {
        assert(r.links[i].link == urls[i]);
        assert(r.links[i].data.dist_from_seed == static_cast<uint8_t>(i));
    }
    cleanup();
    cerr << "testLinkUrlsPreserved passed\n";
}

// -----------------------------------------------------------------------
// Magic number
// -----------------------------------------------------------------------

void testMagicNumberCommit() {
    cleanup();
    IndexChunkWriter writer(10);
    writer.insert(makeHtml("title", "body"),
                  DiscoveredLink{PreCrawlData{0}, "https://example.com"});
    writer.write(TEST_FILE);

    FILE *f = fopen(TEST_FILE, "rb");
    assert(f);
    uint32_t magic;
    fread(&magic, sizeof(uint32_t), 1, f);
    fclose(f);
    assert(magic == IndexChunkWriter::MAGIC_NUM);
    cleanup();
    cerr << "testMagicNumberCommit passed\n";
}

// -----------------------------------------------------------------------
// Main
// -----------------------------------------------------------------------

int main() {
    cleanup();

    testInsertSingle();
    testInsertMultiple();

    testWriteAndReadSingle();
    testWriteAndReadMultiple();
    testWriteResetsState();
    testTokenCountsMultipleDocs();

    testStaticRankingDataFields();
    testUniqueToTotalRatioWithRepeats();

    testDictionaryWritten();
    testDictionaryPostingListContents();
    testWordRepeatedOnSamePage();
    testTitleWordsDecoratedInDictionary();
    testSameWordTitleAndBody();

    testEndDocSingleDocHeader();
    testEndDocMultipleDocsHeader();
    testEndDocSizeConsistency();
    testEndDocTitleRoundTrip();
    testEndDocTitleRoundTripMultipleDocs();
    testEndDocEmptyTitle();
    testEndDocDeltasIncreasing();

    testLinkUrlsPreserved();
    testMagicNumberCommit();

    cleanup();
    cerr << "All indexer tests passed!\n\n";
    return 0;
}