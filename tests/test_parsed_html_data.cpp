#include "HtmlParser.h"
#include "parsed_html_data.h"
#include "types.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>

using namespace std;

// -----------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------

// Build a minimal valid StaticRankingData
static StaticRankingData makeSRD(uint8_t dist = 1) {
    StaticRankingData srd{};
    srd.dist_from_seed = dist;
    srd.has_robots_file = true;
    srd.has_sitemap_file = false;
    srd.HTML_to_words_ratio = 2.5f;
    srd.unique_to_total_words_ratio = 0.7f;
    srd.num_incoming_links = 42;
    return srd;
}

// Build a ParsedHTMLData with the given fields populated
static ParsedHTMLData
makeParsedHTMLData(const Self::string &url, const Self::vector<Self::string> &titleWords,
                   const Self::vector<Self::string> &descWords, const Self::vector<Link> &links,
                   const Self::vector<Self::string> &words, const Self::string &base) {
    // We need a small HTML snippet to construct HtmlParser; but HtmlParser
    // requires parsing actual HTML. Instead, we create the ParsedHTMLData
    // manually by constructing a minimal HTML that produces the right fields.
    // However, HtmlParser's constructor parses HTML, so we build a trivial
    // one and overwrite the fields after.
    const char *dummy = "<html><head><title>x</title></head><body>y</body></html>";
    ParsedHTMLData co{
        .data = IndexedLink{makeSRD(), url},
        .parsed_html_owned = HtmlParser(dummy, strlen(dummy)),
    };

    // Overwrite the parsed fields
    co.parsed_html_owned.titleWords.clear();
    for (auto &w : titleWords)
        co.parsed_html_owned.titleWords.pushBack(Self::string(w));

    co.parsed_html_owned.description.clear();
    for (auto &w : descWords)
        co.parsed_html_owned.description.pushBack(Self::string(w));

    co.parsed_html_owned.links.clear();
    for (auto &l : links) {
        co.parsed_html_owned.links.emplaceBack(Self::string(l.URL));
        for (auto &a : l.anchorText) {
            co.parsed_html_owned.links.back().anchorText.pushBack(Self::string(a));
        }
    }

    co.parsed_html_owned.words.clear();
    for (auto &w : words)
        co.parsed_html_owned.words.pushBack(Self::string(w));

    co.parsed_html_owned.base = base;

    return co;
}

// -----------------------------------------------------------------------
// ParsedHTMLData::encodingSize tests
// -----------------------------------------------------------------------

void testEncodingSizeMinimal() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;
    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, empty_links, empty_vec, "");

    uint32_t size = co.encodingSize();
    // Should be > 0 even with empty vectors (still has size prefixes + IndexedLink)
    assert(size > 0);
    cout << "testEncodingSizeMinimal passed\n";
}

void testEncodingSizeWithData() {
    Self::vector<Self::string> titles;
    titles.pushBack("hello");
    titles.pushBack("world");

    Self::vector<Self::string> desc;
    desc.pushBack("description");

    Self::vector<Link> links;
    Link l1(Self::string("https://link1.com"));
    l1.anchorText.pushBack("anchor1");
    links.pushBack(std::move(l1));

    Self::vector<Self::string> words;
    words.pushBack("word1");
    words.pushBack("word2");
    words.pushBack("word3");

    ParsedHTMLData co = makeParsedHTMLData("https://example.com/page", titles, desc, links, words,
                                           "https://example.com");

    uint32_t size = co.encodingSize();
    assert(size > 0);

    // Size should grow with more data
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;
    ParsedHTMLData co_empty = makeParsedHTMLData("https://example.com/page", empty_vec, empty_vec,
                                                 empty_links, empty_vec, "");
    assert(size > co_empty.encodingSize());
    cout << "testEncodingSizeWithData passed\n";
}

// -----------------------------------------------------------------------
// ParsedHTMLData::write tests
// -----------------------------------------------------------------------

void testWriteReturnsCorrectSize() {
    Self::vector<Self::string> titles;
    titles.pushBack("title");

    Self::vector<Self::string> desc;
    Self::vector<Link> links;
    Self::vector<Self::string> words;
    words.pushBack("body");

    ParsedHTMLData co = makeParsedHTMLData("https://example.com", titles, desc, links, words, "");

    uint32_t enc_size = co.encodingSize();
    char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));

    assert(written == enc_size);
    cout << "testWriteReturnsCorrectSize passed\n";
}

void testWriteEmptyFields() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;
    ParsedHTMLData co =
        makeParsedHTMLData("https://a.com", empty_vec, empty_vec, empty_links, empty_vec, "");

    uint32_t enc_size = co.encodingSize();
    char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written == enc_size);
    assert(written > 0);
    cout << "testWriteEmptyFields passed\n";
}

// -----------------------------------------------------------------------
// ParsedHTMLData write -> ParsedHTMLDataView::read round-trip tests
// -----------------------------------------------------------------------

void testRoundTripEmptyFields() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;
    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, empty_links, empty_vec, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.titleWords.size() == 0);
    assert(view.description.size() == 0);
    assert(view.links.size() == 0);
    assert(view.words.size() == 0);
    assert(view.base.size() == 0);
    cout << "testRoundTripEmptyFields passed\n";
}

void testRoundTripTitleWords() {
    Self::vector<Self::string> titles;
    titles.pushBack("search");
    titles.pushBack("engine");
    titles.pushBack("project");

    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;
    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", titles, empty_vec, empty_links, empty_vec, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.titleWords.size() == 3);
    assert(view.titleWords[0] == Self::string_view("search"));
    assert(view.titleWords[1] == Self::string_view("engine"));
    assert(view.titleWords[2] == Self::string_view("project"));
    cout << "testRoundTripTitleWords passed\n";
}

void testRoundTripDescription() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Self::string> desc;
    desc.pushBack("a");
    desc.pushBack("description");

    Self::vector<Link> empty_links;
    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, desc, empty_links, empty_vec, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.description.size() == 2);
    assert(view.description[0] == Self::string_view("a"));
    assert(view.description[1] == Self::string_view("description"));
    cout << "testRoundTripDescription passed\n";
}

void testRoundTripLinks() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> links;

    Link l1(Self::string("https://link1.com/page"));
    l1.anchorText.pushBack("click");
    l1.anchorText.pushBack("here");
    links.pushBack(std::move(l1));

    Link l2(Self::string("https://link2.org"));
    l2.anchorText.pushBack("another");
    links.pushBack(std::move(l2));

    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, links, empty_vec, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.links.size() == 2);

    // Link 1: URL is strip-encoded (without https://)
    assert(view.links[0].URL == Self::string_view("link1.com/page"));
    assert(view.links[0].anchorText.size() == 2);
    assert(view.links[0].anchorText[0] == Self::string_view("click"));
    assert(view.links[0].anchorText[1] == Self::string_view("here"));

    // Link 2
    assert(view.links[1].URL == Self::string_view("link2.org"));
    assert(view.links[1].anchorText.size() == 1);
    assert(view.links[1].anchorText[0] == Self::string_view("another"));
    cout << "testRoundTripLinks passed\n";
}

void testRoundTripWords() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;

    Self::vector<Self::string> words;
    words.pushBack("the");
    words.pushBack("quick");
    words.pushBack("brown");
    words.pushBack("fox");

    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, empty_links, words, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.words.size() == 4);
    assert(view.words[0] == Self::string_view("the"));
    assert(view.words[1] == Self::string_view("quick"));
    assert(view.words[2] == Self::string_view("brown"));
    assert(view.words[3] == Self::string_view("fox"));
    cout << "testRoundTripWords passed\n";
}

void testRoundTripBase() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;

    ParsedHTMLData co = makeParsedHTMLData("https://example.com", empty_vec, empty_vec, empty_links,
                                           empty_vec, "https://example.com/base");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.base == Self::string_view("https://example.com/base"));
    cout << "testRoundTripBase passed\n";
}

void testRoundTripAllFields() {
    Self::vector<Self::string> titles;
    titles.pushBack("my");
    titles.pushBack("page");

    Self::vector<Self::string> desc;
    desc.pushBack("cool");
    desc.pushBack("description");

    Self::vector<Link> links;
    Link l1(Self::string("https://other.com/ref"));
    l1.anchorText.pushBack("see");
    l1.anchorText.pushBack("also");
    links.pushBack(std::move(l1));

    Self::vector<Self::string> words;
    words.pushBack("hello");
    words.pushBack("world");
    words.pushBack("foo");
    words.pushBack("bar");
    words.pushBack("baz");

    ParsedHTMLData co = makeParsedHTMLData("https://example.com/article", titles, desc, links,
                                           words, "https://example.com");

    alignas(StaticRankingData) char buf[16384];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);
    assert(written == co.encodingSize());

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    // Verify IndexedLink data is accessible
    assert(view.data.data != nullptr);

    // title words
    assert(view.titleWords.size() == 2);
    assert(view.titleWords[0] == Self::string_view("my"));
    assert(view.titleWords[1] == Self::string_view("page"));

    // description
    assert(view.description.size() == 2);
    assert(view.description[0] == Self::string_view("cool"));
    assert(view.description[1] == Self::string_view("description"));

    // links
    assert(view.links.size() == 1);
    assert(view.links[0].URL == Self::string_view("other.com/ref"));
    assert(view.links[0].anchorText.size() == 2);
    assert(view.links[0].anchorText[0] == Self::string_view("see"));
    assert(view.links[0].anchorText[1] == Self::string_view("also"));

    // words
    assert(view.words.size() == 5);
    assert(view.words[0] == Self::string_view("hello"));
    assert(view.words[1] == Self::string_view("world"));
    assert(view.words[2] == Self::string_view("foo"));
    assert(view.words[3] == Self::string_view("bar"));
    assert(view.words[4] == Self::string_view("baz"));

    // base
    assert(view.base == Self::string_view("https://example.com"));

    cout << "testRoundTripAllFields passed\n";
}

// -----------------------------------------------------------------------
// Edge case: many words (tests uint32_t word count prefix)
// -----------------------------------------------------------------------

void testRoundTripManyWords() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;

    Self::vector<Self::string> words;
    const uint32_t word_count = 500;
    for (uint32_t i = 0; i < word_count; ++i) {
        // Create varying word lengths
        Self::string w("w");
        char digit = '0' + (i % 10);
        w += Self::string(&digit, 1);
        words.pushBack(std::move(w));
    }

    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, empty_links, words, "");

    char *buf = new char[65536];
    uint32_t written = co.write(buf, buf + 65536);
    assert(written > 0);
    assert(written == co.encodingSize());

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.words.size() == word_count);
    // Spot check a few
    assert(view.words[0] == Self::string_view("w0"));
    assert(view.words[10] == Self::string_view("w0"));
    assert(view.words[5] == Self::string_view("w5"));

    delete[] buf;
    cout << "testRoundTripManyWords passed\n";
}

// -----------------------------------------------------------------------
// Edge case: multiple links with varying anchor text counts
// -----------------------------------------------------------------------

void testRoundTripMultipleLinksVaryingAnchors() {
    Self::vector<Self::string> empty_vec;

    Self::vector<Link> links;

    // Link with no anchor text
    Link l1(Self::string("https://noanchor.com"));
    links.pushBack(std::move(l1));

    // Link with one anchor word
    Link l2(Self::string("https://oneanchor.com/page"));
    l2.anchorText.pushBack("single");
    links.pushBack(std::move(l2));

    // Link with many anchor words
    Link l3(Self::string("https://manyanchor.com/path"));
    l3.anchorText.pushBack("this");
    l3.anchorText.pushBack("is");
    l3.anchorText.pushBack("a");
    l3.anchorText.pushBack("long");
    l3.anchorText.pushBack("anchor");
    l3.anchorText.pushBack("text");
    links.pushBack(std::move(l3));

    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, links, empty_vec, "");

    alignas(StaticRankingData) char buf[16384];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.links.size() == 3);

    // Link 1: no anchors
    assert(view.links[0].URL == Self::string_view("noanchor.com"));
    assert(view.links[0].anchorText.size() == 0);

    // Link 2: one anchor
    assert(view.links[1].URL == Self::string_view("oneanchor.com/page"));
    assert(view.links[1].anchorText.size() == 1);
    assert(view.links[1].anchorText[0] == Self::string_view("single"));

    // Link 3: many anchors
    assert(view.links[2].URL == Self::string_view("manyanchor.com/path"));
    assert(view.links[2].anchorText.size() == 6);
    assert(view.links[2].anchorText[0] == Self::string_view("this"));
    assert(view.links[2].anchorText[5] == Self::string_view("text"));

    cout << "testRoundTripMultipleLinksVaryingAnchors passed\n";
}

// -----------------------------------------------------------------------
// encodingSize matches write for various configurations
// -----------------------------------------------------------------------

void testEncodingSizeMatchesWriteVariousConfigs() {
    struct TestConfig {
        int num_titles;
        int num_desc;
        int num_links;
        int num_words;
        bool has_base;
    };

    TestConfig configs[] = {
        {0, 0, 0, 0, false}, {1, 0, 0, 0, false}, {0, 1, 0, 0, false}, {0, 0, 1, 0, false},
        {0, 0, 0, 1, false}, {0, 0, 0, 0, true},  {3, 2, 2, 10, true}, {5, 5, 5, 100, true},
    };

    for (auto &cfg : configs) {
        Self::vector<Self::string> titles, desc, words;
        Self::vector<Link> links;

        for (int i = 0; i < cfg.num_titles; ++i)
            titles.pushBack("title");
        for (int i = 0; i < cfg.num_desc; ++i)
            desc.pushBack("desc");
        for (int i = 0; i < cfg.num_links; ++i) {
            Link l(Self::string("https://l.com"));
            l.anchorText.pushBack("a");
            links.pushBack(std::move(l));
        }
        for (int i = 0; i < cfg.num_words; ++i)
            words.pushBack("word");

        Self::string base_str = cfg.has_base ? "https://base.com" : "";

        ParsedHTMLData co =
            makeParsedHTMLData("https://example.com", titles, desc, links, words, base_str);

        char buf[65536];
        uint32_t written = co.write(buf, buf + sizeof(buf));
        uint32_t enc_size = co.encodingSize();
        assert(written == enc_size);
    }
    cout << "testEncodingSizeMatchesWriteVariousConfigs passed\n";
}

// -----------------------------------------------------------------------
// ParsedHTMLDataView::read correctly advances through IndexedLink
// -----------------------------------------------------------------------

void testParsedHTMLDataViewReadsIndexedLinkData() {
    Self::vector<Self::string> titles;
    titles.pushBack("test");

    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;

    ParsedHTMLData co = makeParsedHTMLData("https://example.com/page", titles, empty_vec,
                                           empty_links, empty_vec, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    // The IndexedLinkView should have been constructed from the buffer
    assert(view.data.data != nullptr);
    // Check dist_from_seed matches what we set in makeSRD()
    assert(view.data.data->dist_from_seed == 1);
    assert(view.data.data->has_robots_file == true);
    assert(view.data.data->has_sitemap_file == false);
    assert(fabs(view.data.data->HTML_to_words_ratio - 2.5f) < 1e-6f);
    assert(fabs(view.data.data->unique_to_total_words_ratio - 0.7f) < 1e-6f);

    cout << "testParsedHTMLDataViewReadsIndexedLinkData passed\n";
}

// -----------------------------------------------------------------------
// Test single-character strings
// -----------------------------------------------------------------------

void testRoundTripSingleCharStrings() {
    Self::vector<Self::string> titles;
    titles.pushBack("a");

    Self::vector<Self::string> desc;
    desc.pushBack("b");

    Self::vector<Link> links;
    Link l1(Self::string("https://x.co"));
    l1.anchorText.pushBack("c");
    links.pushBack(std::move(l1));

    Self::vector<Self::string> words;
    words.pushBack("d");

    ParsedHTMLData co = makeParsedHTMLData("https://y.co", titles, desc, links, words, "e");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.titleWords.size() == 1);
    assert(view.titleWords[0] == Self::string_view("a"));
    assert(view.description[0] == Self::string_view("b"));
    assert(view.links[0].anchorText[0] == Self::string_view("c"));
    assert(view.words[0] == Self::string_view("d"));
    assert(view.base == Self::string_view("e"));

    cout << "testRoundTripSingleCharStrings passed\n";
}

// -----------------------------------------------------------------------
// Test that ParsedHTMLDataView string_views point into the original buffer
// -----------------------------------------------------------------------

void testViewsPointIntoBuffer() {
    Self::vector<Self::string> titles;
    titles.pushBack("hello");

    Self::vector<Self::string> words;
    words.pushBack("world");

    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;

    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", titles, empty_vec, empty_links, words, "base");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    // The string_view data pointers should point within buf
    assert(view.titleWords[0].data() >= buf);
    assert(view.titleWords[0].data() < buf + written);
    assert(view.words[0].data() >= buf);
    assert(view.words[0].data() < buf + written);
    assert(view.base.data() >= buf);
    assert(view.base.data() < buf + written);

    cout << "testViewsPointIntoBuffer passed\n";
}

// -----------------------------------------------------------------------
// Test link URL encoding (LinkCodec strips https://)
// -----------------------------------------------------------------------

void testLinkUrlEncoding() {
    Self::vector<Self::string> empty_vec;
    Self::vector<Link> links;
    Link l1(Self::string("https://www.google.com/search"));
    links.pushBack(std::move(l1));

    ParsedHTMLData co =
        makeParsedHTMLData("https://example.com", empty_vec, empty_vec, links, empty_vec, "");

    alignas(StaticRankingData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.links.size() == 1);
    // LinkCodec strips "https://" so the view should show stripped URL
    assert(view.links[0].URL == Self::string_view("www.google.com/search"));

    cout << "testLinkUrlEncoding passed\n";
}

// -----------------------------------------------------------------------
// main
// -----------------------------------------------------------------------

int main() {
    // encodingSize tests
    testEncodingSizeMinimal();
    testEncodingSizeWithData();

    // write tests
    testWriteReturnsCorrectSize();
    testWriteEmptyFields();

    // Round-trip: write ParsedHTMLData -> read ParsedHTMLDataView
    testRoundTripEmptyFields();
    testRoundTripTitleWords();
    testRoundTripDescription();
    testRoundTripLinks();
    testRoundTripWords();
    testRoundTripBase();
    testRoundTripAllFields();

    // Edge cases
    testRoundTripManyWords();
    testRoundTripMultipleLinksVaryingAnchors();
    testEncodingSizeMatchesWriteVariousConfigs();
    testRoundTripSingleCharStrings();

    // ParsedHTMLDataView specific
    testParsedHTMLDataViewReadsIndexedLinkData();
    testViewsPointIntoBuffer();
    testLinkUrlEncoding();

    cout << "\nAll parsed_html_data tests passed!\n";
    return 0;
}
