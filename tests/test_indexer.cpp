#include "GenericHashBlob.h"
#include "HtmlParser.h"
#include "index_types.h"
#include "indexer.h"
#include "types.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <unistd.h>

using namespace std;

static const char *TEST_FILE = "/tmp/test_indexer_chunk.bin";

void cleanup() { remove(TEST_FILE); }

// Helper: build a minimal HTML string with title and body
// Returns an HtmlParser parsed from that HTML
HtmlParser makeHtml(const char *title, const char *body) {
    Self::string html;
    html += "<html><head><title>";
    html += title;
    html += "</title></head><body><p>";
    html += body;
    html += "</p></body></html>";
    return HtmlParser(html.cstr(), html.size());
}

HtmlParser makeHtmlWithLinks(const char *title, const char *body,
                             const Self::vector<Self::string> &urls) {
    Self::string html;
    html += "<html><head><title>";
    html += title;
    html += "</title></head><body><p>";
    html += body;
    html += "</p>";
    for (size_t i = 0; i < urls.size(); ++i) {
        html += "<a href=\"";
        html += urls[i];
        html += "\">link";
        html += "</a> ";
    }
    html += "</body></html>";
    return HtmlParser(html.cstr(), html.size());
}

// -----------------------------------------------------------------------
// Insert tests
// -----------------------------------------------------------------------

void testInsertSingle() {
    IndexChunkWriter writer(10);
    auto parsed = makeHtml("Hello World", "this is a test page");
    DiscoveredLink dl{PreCrawlData{1}, "https://example.com/page"};
    bool ok = writer.insert(std::move(parsed), std::move(dl));
    assert(ok);
    cout << "testInsertSingle passed\n";
}

void testInsertMultiple() {
    IndexChunkWriter writer(10);
    for (int i = 0; i < 5; ++i) {
        Self::string title = "Title ";
        title += Self::string(to_string(i).c_str());
        Self::string body = "body text for page ";
        body += Self::string(to_string(i).c_str());
        auto parsed = makeHtml(title.cstr(), body.cstr());
        Self::string url = "https://site" + Self::string(to_string(i).c_str()) + ".com/page";
        DiscoveredLink dl{PreCrawlData{static_cast<uint8_t>(i)}, url};
        bool ok = writer.insert(std::move(parsed), std::move(dl));
        assert(ok);
    }
    cout << "testInsertMultiple passed\n";
}

// -----------------------------------------------------------------------
// Special chars counting
// -----------------------------------------------------------------------

void testSpecialCharsInTitle() {
    IndexChunkWriter writer(10);
    // Title "Hello World" — all letters and space, expect 0 special chars
    auto parsed = makeHtml("Hello World", "some body text here");
    DiscoveredLink dl{PreCrawlData{0}, "https://example.com"};
    // Write the chunk to disk, then read back the StaticRankingData
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    // Read back: magic(4) + num_links(4) + offsets((1+1)*8) + data
    FILE *f = fopen(TEST_FILE, "rb");
    assert(f);
    uint32_t magic;
    fread(&magic, sizeof(uint32_t), 1, f);
    assert(magic == IndexChunkWriter::MAGIC_NUM);
    uint32_t num_links;
    fread(&num_links, sizeof(uint32_t), 1, f);
    assert(num_links == 1);

    // read offsets
    Fileoffset off0, off1;
    fread(&off0, sizeof(Fileoffset), 1, f);
    fread(&off1, sizeof(Fileoffset), 1, f);
    assert(off1 > off0);

    // seek to the link data
    fseek(f, off0, SEEK_SET);
    size_t link_size = off1 - off0;
    char *buf = new char[link_size];
    fread(buf, 1, link_size, f);
    fclose(f);

    IndexedLink il = IndexedLink::read(buf, buf + link_size);
    // "Hello World" — all letters and space, no special chars
    assert(il.data.num_special_chars_in_title == 0);
    assert(il.data.title_words_len == 2); // "Hello" and "World" parsed as 2 title words
    delete[] buf;
    cleanup();
    cout << "testSpecialCharsInTitle passed\n";
}

void testSpecialCharsWithPunctuation() {
    IndexChunkWriter writer(10);
    // Use raw HTML so we control the title exactly
    // Title "Hi!!!" will have 3 special chars (the 3 exclamation marks)
    const char *html = "<html><head><title>Hi!!!</title></head><body><p>word</p></body></html>";
    HtmlParser parsed(html, strlen(html));
    DiscoveredLink dl{PreCrawlData{0}, "https://example.com"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    FILE *f = fopen(TEST_FILE, "rb");
    assert(f);
    uint32_t magic;
    fread(&magic, sizeof(uint32_t), 1, f);
    assert(magic == IndexChunkWriter::MAGIC_NUM);
    uint32_t num_links;
    fread(&num_links, sizeof(uint32_t), 1, f);
    assert(num_links == 1);
    Fileoffset off0, off1;
    fread(&off0, sizeof(Fileoffset), 1, f);
    fread(&off1, sizeof(Fileoffset), 1, f);
    fseek(f, off0, SEEK_SET);
    size_t link_size = off1 - off0;
    char *buf = new char[link_size];
    fread(buf, 1, link_size, f);
    fclose(f);

    IndexedLink il = IndexedLink::read(buf, buf + link_size);
    // "Hi!!!" => 'H','i' are alpha, '!','!','!' are special => 3
    assert(il.data.num_special_chars_in_title == 3);
    delete[] buf;
    cleanup();
    cout << "testSpecialCharsWithPunctuation passed\n";
}

// -----------------------------------------------------------------------
// Write and read back tests
// -----------------------------------------------------------------------

// Helper: read back all IndexedLinks from a chunk file
struct ChunkReader {
    uint32_t magic;
    uint32_t num_links;
    size_t num_tokens;
    size_t num_unique_tokens;
    Self::vector<IndexedLink> links;

    ChunkReader(const char *filepath) {
        FILE *f = fopen(filepath, "rb");
        assert(f);
        fread(&magic, sizeof(uint32_t), 1, f);
        fread(&num_links, sizeof(uint32_t), 1, f);

        // read N+1 offsets
        Self::vector<Fileoffset> offsets;
        offsets.resize(num_links + 1);
        fread(offsets.data(), sizeof(Fileoffset), num_links + 1, f);

        // read each link
        for (uint32_t i = 0; i < num_links; ++i) {
            size_t size = offsets[i + 1] - offsets[i];
            char *buf = new char[size];
            fseek(f, offsets[i], SEEK_SET);
            fread(buf, 1, size, f);
            links.pushBack(IndexedLink::read(buf, buf + size));
            delete[] buf;
        }

        // read dictionary metadata
        fseek(f, offsets[num_links], SEEK_SET);
        fread(&num_tokens, sizeof(size_t), 1, f);
        fread(&num_unique_tokens, sizeof(size_t), 1, f);
        fclose(f);
    }
};

void testWriteAndReadSingle() {
    cleanup();
    IndexChunkWriter writer(10);
    auto parsed = makeHtml("Test Title", "hello world foo bar");
    DiscoveredLink dl{PreCrawlData{3}, "https://example.com/page"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    assert(reader.magic == IndexChunkWriter::MAGIC_NUM);
    assert(reader.num_links == 1);
    assert(reader.links[0].data.dist_from_seed == 3);
    assert(reader.links[0].link == "https://example.com/page");
    assert(reader.links[0].data.title_words_len == 2); // "Test", "Title"
    assert(reader.num_tokens > 0);
    assert(reader.num_unique_tokens > 0);
    cleanup();
    cout << "testWriteAndReadSingle passed\n";
}

void testWriteAndReadMultiple() {
    cleanup();
    IndexChunkWriter writer(10);
    const int N = 5;
    Self::vector<Self::string> urls;
    for (int i = 0; i < N; ++i) {
        Self::string title = "Page ";
        title += Self::string(to_string(i).c_str());
        Self::string body = "content for page ";
        body += Self::string(to_string(i).c_str());
        auto parsed = makeHtml(title.cstr(), body.cstr());
        Self::string url = "https://site" + Self::string(to_string(i).c_str()) + ".com/p";
        urls.pushBack(url);
        DiscoveredLink dl{PreCrawlData{static_cast<uint8_t>(i)}, url};
        writer.insert(std::move(parsed), std::move(dl));
    }
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    assert(reader.magic == IndexChunkWriter::MAGIC_NUM);
    assert(reader.num_links == N);
    for (int i = 0; i < N; ++i) {
        assert(reader.links[i].data.dist_from_seed == static_cast<uint8_t>(i));
        assert(reader.links[i].link == urls[i]);
    }
    cleanup();
    cout << "testWriteAndReadMultiple passed\n";
}

void testWriteResetsState() {
    cleanup();
    IndexChunkWriter writer(10);

    // First chunk
    auto parsed1 = makeHtml("First", "first body");
    DiscoveredLink dl1{PreCrawlData{1}, "https://first.com"};
    writer.insert(std::move(parsed1), std::move(dl1));
    writer.write(TEST_FILE);

    ChunkReader reader1(TEST_FILE);
    assert(reader1.num_links == 1);
    assert(reader1.links[0].link == "https://first.com");

    // Second chunk — writer should have been reset
    auto parsed2 = makeHtml("Second", "second body");
    DiscoveredLink dl2{PreCrawlData{2}, "https://second.com"};
    writer.insert(std::move(parsed2), std::move(dl2));
    writer.write(TEST_FILE);

    ChunkReader reader2(TEST_FILE);
    assert(reader2.num_links == 1);
    assert(reader2.links[0].data.dist_from_seed == 2);
    assert(reader2.links[0].link == "https://second.com");
    cleanup();
    cout << "testWriteResetsState passed\n";
}

// -----------------------------------------------------------------------
// StaticRankingData field correctness
// -----------------------------------------------------------------------

void testStaticRankingDataFields() {
    cleanup();
    IndexChunkWriter writer(10);
    // title: "abc" (3 chars, 0 special), body: "x y z" (3 words)
    // total words: 1 (title) + 3 (body) = 4
    // original_html_size / num_words = HTML_to_words_ratio
    // unique / total = unique_to_total_words_ratio
    const char *html = "<html><head><title>abc</title></head><body><p>x y z</p></body></html>";
    HtmlParser parsed(html, strlen(html));
    size_t html_size = parsed.original_html_size;
    size_t title_count = parsed.titleWords.size();
    size_t word_count = parsed.words.size();
    size_t total_words = title_count + word_count;

    DiscoveredLink dl{PreCrawlData{5}, "https://example.com"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    assert(reader.num_links == 1);
    const auto &data = reader.links[0].data;
    assert(data.dist_from_seed == 5);
    assert(data.title_words_len == static_cast<uint16_t>(title_count));
    assert(data.num_special_chars_in_title == 0); // "abc" has no special chars

    float expected_ratio = static_cast<float>(html_size) / total_words;
    assert(fabs(data.HTML_to_words_ratio - expected_ratio) < 0.01f);

    // unique_to_total: all words are unique ("abc"@, "x", "y", "z")
    // word_freq_counter counts per-page, all 4 unique out of 4 total
    assert(data.unique_to_total_words_ratio > 0.0f);
    assert(data.unique_to_total_words_ratio <= 1.0f);
    cleanup();
    cout << "testStaticRankingDataFields passed\n";
}

// -----------------------------------------------------------------------
// Dictionary (inverted index) verification
// -----------------------------------------------------------------------

void testDictionaryWritten() {
    cleanup();
    IndexChunkWriter writer(10);
    const char *html =
        "<html><head><title>hello</title></head><body><p>world foo bar</p></body></html>";
    HtmlParser parsed(html, strlen(html));
    DiscoveredLink dl{PreCrawlData{0}, "https://example.com"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    // title: "hello" (1 word) + body: "world", "foo", "bar" (3 words)
    // + 1 end_token = 5 total tokens
    assert(reader.num_tokens == 5);
    // unique: "hello@", "world", "foo", "bar", end_token = 5
    assert(reader.num_unique_tokens == 5);

    // Verify the GenericHashBlob is readable at the right offset
    // The dictionary offset is after all the link data + 2 size_t's
    Fileoffset dict_offset;
    {
        FILE *f = fopen(TEST_FILE, "rb");
        assert(f);
        uint32_t magic, nl;
        fread(&magic, 4, 1, f);
        fread(&nl, 4, 1, f);
        // skip to last offset to find start of dictionary section
        Fileoffset last_off;
        fseek(f, sizeof(uint32_t) + sizeof(uint32_t) + nl * sizeof(Fileoffset), SEEK_SET);
        fread(&last_off, sizeof(Fileoffset), 1, f);
        dict_offset = last_off + 2 * sizeof(size_t);
        fclose(f);
    }

    // Read the hash blob at that offset
    Self::GenericHashFile dict_reader(TEST_FILE, dict_offset);
    const Self::GenericHashBlob *blob = dict_reader.Blob();
    assert(blob != nullptr);

    // "world" should be in the dictionary
    const Self::GenericSerialTuple *entry = blob->Find("world");
    assert(entry != nullptr);

    // "foo" should be in the dictionary
    entry = blob->Find("foo");
    assert(entry != nullptr);

    // "bar" should be in the dictionary
    entry = blob->Find("bar");
    assert(entry != nullptr);

    // non-existent word should not be found
    entry = blob->Find("nonexistent");
    assert(entry == nullptr);

    cleanup();
    cout << "testDictionaryWritten passed\n";
}

void testDictionaryPostingListContents() {
    cleanup();
    IndexChunkWriter writer(10);

    // Insert two pages that share the word "shared"
    const char *html1 =
        "<html><head><title>one</title></head><body><p>shared unique1</p></body></html>";
    const char *html2 =
        "<html><head><title>two</title></head><body><p>shared unique2</p></body></html>";

    HtmlParser p1(html1, strlen(html1));
    HtmlParser p2(html2, strlen(html2));
    DiscoveredLink dl1{PreCrawlData{0}, "https://a.com"};
    DiscoveredLink dl2{PreCrawlData{1}, "https://b.com"};
    writer.insert(std::move(p1), std::move(dl1));
    writer.insert(std::move(p2), std::move(dl2));
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    assert(reader.num_links == 2);

    // Find dictionary offset
    Fileoffset dict_offset;
    {
        FILE *f = fopen(TEST_FILE, "rb");
        assert(f);
        uint32_t magic, nl;
        fread(&magic, 4, 1, f);
        fread(&nl, 4, 1, f);
        Fileoffset last_off;
        fseek(f, sizeof(uint32_t) + sizeof(uint32_t) + nl * sizeof(Fileoffset), SEEK_SET);
        fread(&last_off, sizeof(Fileoffset), 1, f);
        dict_offset = last_off + 2 * sizeof(size_t);
        fclose(f);
    }

    Self::GenericHashFile dict_reader(TEST_FILE, dict_offset);
    const Self::GenericHashBlob *blob = dict_reader.Blob();
    assert(blob != nullptr);

    // "shared" appears in 2 documents
    const Self::GenericSerialTuple *entry = blob->Find("shared");
    assert(entry != nullptr);
    const auto *header = reinterpret_cast<const PostingList::DiskHeader *>(entry->ValueDataPtr());
    assert(header->num_doc_occurrences == 2);
    assert(header->num_posts == 2);

    // "unique1" appears in 1 document
    entry = blob->Find("unique1");
    assert(entry != nullptr);
    header = reinterpret_cast<const PostingList::DiskHeader *>(entry->ValueDataPtr());
    assert(header->num_doc_occurrences == 1);
    assert(header->num_posts == 1);

    // "unique2" appears in 1 document
    entry = blob->Find("unique2");
    assert(entry != nullptr);
    header = reinterpret_cast<const PostingList::DiskHeader *>(entry->ValueDataPtr());
    assert(header->num_doc_occurrences == 1);
    assert(header->num_posts == 1);

    cleanup();
    cout << "testDictionaryPostingListContents passed\n";
}

// -----------------------------------------------------------------------
// Title-decorated words have Title token appended
// -----------------------------------------------------------------------

void testTitleWordsDecoratedInDictionary() {
    cleanup();
    IndexChunkWriter writer(10);
    const char *html = "<html><head><title>hello</title></head><body><p>world</p></body></html>";
    HtmlParser parsed(html, strlen(html));
    DiscoveredLink dl{PreCrawlData{0}, "https://example.com"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    Fileoffset dict_offset;
    {
        FILE *f = fopen(TEST_FILE, "rb");
        assert(f);
        uint32_t magic, nl;
        fread(&magic, 4, 1, f);
        fread(&nl, 4, 1, f);
        Fileoffset last_off;
        fseek(f, sizeof(uint32_t) + sizeof(uint32_t) + nl * sizeof(Fileoffset), SEEK_SET);
        fread(&last_off, sizeof(Fileoffset), 1, f);
        dict_offset = last_off + 2 * sizeof(size_t);
        fclose(f);
    }

    Self::GenericHashFile dict_reader(TEST_FILE, dict_offset);
    const Self::GenericHashBlob *blob = dict_reader.Blob();
    assert(blob != nullptr);

    // "hello" + Title token '@' should be in the dictionary
    Self::string title_key("hello");
    title_key.pushBack(static_cast<char>(TokenType::Title));
    const Self::GenericSerialTuple *entry = blob->Find(title_key);
    assert(entry != nullptr);

    // plain "hello" (without title marker) should NOT be in the dictionary
    entry = blob->Find("hello");
    assert(entry == nullptr);

    // "world" is a body word — no decoration
    entry = blob->Find("world");
    assert(entry != nullptr);

    cleanup();
    cout << "testTitleWordsDecoratedInDictionary passed\n";
}

// -----------------------------------------------------------------------
// End-of-doc token
// -----------------------------------------------------------------------

void testEndOfDocToken() {
    cleanup();
    IndexChunkWriter writer(10);
    const char *html = "<html><head><title>a</title></head><body><p>b</p></body></html>";
    HtmlParser parsed(html, strlen(html));
    DiscoveredLink dl{PreCrawlData{0}, "https://example.com"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    Fileoffset dict_offset;
    {
        FILE *f = fopen(TEST_FILE, "rb");
        assert(f);
        uint32_t magic, nl;
        fread(&magic, 4, 1, f);
        fread(&nl, 4, 1, f);
        Fileoffset last_off;
        fseek(f, sizeof(uint32_t) + sizeof(uint32_t) + nl * sizeof(Fileoffset), SEEK_SET);
        fread(&last_off, sizeof(Fileoffset), 1, f);
        dict_offset = last_off + 2 * sizeof(size_t);
        fclose(f);
    }

    Self::GenericHashFile dict_reader(TEST_FILE, dict_offset);
    const Self::GenericHashBlob *blob = dict_reader.Blob();
    assert(blob != nullptr);

    // End-of-doc token ('%') should be in the dictionary
    Self::string eod_key(1, static_cast<char>(TokenType::EndOfDoc));
    const Self::GenericSerialTuple *entry = blob->Find(eod_key);
    assert(entry != nullptr);
    const auto *header = reinterpret_cast<const PostingList::DiskHeader *>(entry->ValueDataPtr());
    assert(header->num_doc_occurrences == 1);
    assert(header->num_posts == 1);

    cleanup();
    cout << "testEndOfDocToken passed\n";
}

// -----------------------------------------------------------------------
// Multiple docs end-of-doc tokens
// -----------------------------------------------------------------------

void testEndOfDocMultipleDocs() {
    cleanup();
    IndexChunkWriter writer(10);
    for (int i = 0; i < 3; ++i) {
        const char *html = "<html><head><title>t</title></head><body><p>w</p></body></html>";
        HtmlParser parsed(html, strlen(html));
        Self::string url = "https://s" + Self::string(to_string(i).c_str()) + ".com";
        DiscoveredLink dl{PreCrawlData{0}, url};
        writer.insert(std::move(parsed), std::move(dl));
    }
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    assert(reader.num_links == 3);

    Fileoffset dict_offset;
    {
        FILE *f = fopen(TEST_FILE, "rb");
        assert(f);
        uint32_t magic, nl;
        fread(&magic, 4, 1, f);
        fread(&nl, 4, 1, f);
        Fileoffset last_off;
        fseek(f, sizeof(uint32_t) + sizeof(uint32_t) + nl * sizeof(Fileoffset), SEEK_SET);
        fread(&last_off, sizeof(Fileoffset), 1, f);
        dict_offset = last_off + 2 * sizeof(size_t);
        fclose(f);
    }

    Self::GenericHashFile dict_reader(TEST_FILE, dict_offset);
    const Self::GenericHashBlob *blob = dict_reader.Blob();
    assert(blob != nullptr);

    Self::string eod_key(1, static_cast<char>(TokenType::EndOfDoc));
    const Self::GenericSerialTuple *entry = blob->Find(eod_key);
    assert(entry != nullptr);
    const auto *header = reinterpret_cast<const PostingList::DiskHeader *>(entry->ValueDataPtr());
    assert(header->num_doc_occurrences == 3);
    assert(header->num_posts == 3);

    cleanup();
    cout << "testEndOfDocMultipleDocs passed\n";
}

// -----------------------------------------------------------------------
// Link data preserved through write/read
// -----------------------------------------------------------------------

void testLinkUrlsPreserved() {
    cleanup();
    IndexChunkWriter writer(10);
    Self::vector<Self::string> expected_urls;
    for (int i = 0; i < 8; ++i) {
        Self::string url =
            "https://domain" + Self::string(to_string(i).c_str()) + ".example.com/path/page";
        expected_urls.pushBack(url);
        const char *html = "<html><head><title>t</title></head><body><p>w</p></body></html>";
        HtmlParser parsed(html, strlen(html));
        DiscoveredLink dl{PreCrawlData{static_cast<uint8_t>(i)}, url};
        writer.insert(std::move(parsed), std::move(dl));
    }
    writer.write(TEST_FILE);

    ChunkReader reader(TEST_FILE);
    assert(reader.num_links == 8);
    for (int i = 0; i < 8; ++i) {
        assert(reader.links[i].link == expected_urls[i]);
        assert(reader.links[i].data.dist_from_seed == static_cast<uint8_t>(i));
    }
    cleanup();
    cout << "testLinkUrlsPreserved passed\n";
}

// -----------------------------------------------------------------------
// Magic number is written last (commit pattern)
// -----------------------------------------------------------------------

void testMagicNumberCommit() {
    cleanup();
    IndexChunkWriter writer(10);
    auto parsed = makeHtml("title", "body word");
    DiscoveredLink dl{PreCrawlData{0}, "https://example.com"};
    writer.insert(std::move(parsed), std::move(dl));
    writer.write(TEST_FILE);

    FILE *f = fopen(TEST_FILE, "rb");
    assert(f);
    uint32_t magic;
    fread(&magic, sizeof(uint32_t), 1, f);
    assert(magic == IndexChunkWriter::MAGIC_NUM);
    fclose(f);
    cleanup();
    cout << "testMagicNumberCommit passed\n";
}

// -----------------------------------------------------------------------
// Main
// -----------------------------------------------------------------------

int main() {
    cleanup();

    // Insert
    testInsertSingle();
    testInsertMultiple();

    // Special chars
    testSpecialCharsInTitle();
    testSpecialCharsWithPunctuation();

    // Write / Read
    testWriteAndReadSingle();
    testWriteAndReadMultiple();
    testWriteResetsState();

    // StaticRankingData fields
    testStaticRankingDataFields();

    // Dictionary
    testDictionaryWritten();
    testDictionaryPostingListContents();
    testTitleWordsDecoratedInDictionary();
    testEndOfDocToken();
    testEndOfDocMultipleDocs();

    // Link data
    testLinkUrlsPreserved();

    // Commit pattern
    testMagicNumberCommit();

    cleanup();
    cout << "All indexer tests passed!\n";
    return 0;
}
