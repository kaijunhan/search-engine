#include "HtmlParser.h"
#include "VectorLib.h"
#include "disk_queue.h"
#include "disk_queue_viewer.h"
#include "link_data.h"
#include "parsed_html_data.h"
#include "types.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

// -----------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------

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
    const Self::string dummy("<html><head><title>x</title></head><body>y</body></html>");
    auto tmp = HtmlParser(dummy);
    tmp.valid = true;
    ParsedHTMLData co{
        .data = StoredLink{{1, false, false}, url},
        .parsed_html_owned = std::move(tmp),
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
    // Should be > 0 even with empty vectors (still has size prefixes + DiscoveredLink)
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[16384];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);
    assert(written == co.encodingSize());

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    // Verify StoredLink data is accessible
    assert(view.data.data != nullptr);
    assert(view.data.data->dist_from_seed() == 1);
    assert(view.data.data->has_robots_file() == false);
    assert(view.data.data->has_sitemap_file() == false);
    assert(view.data.link == Self::string_view("example.com/article"));
    assert(view.min_shingles_hash == co.parsed_html_owned.min_shingles_hash);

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

    alignas(PreCrawlData) char buf[16384];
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
// ParsedHTMLDataView::read correctly advances through StoredLink
// -----------------------------------------------------------------------

void testParsedHTMLDataViewReadsStoredLinkDataAndShingles() {
    Self::vector<Self::string> titles;
    titles.pushBack("test");

    Self::vector<Self::string> empty_vec;
    Self::vector<Link> empty_links;

    ParsedHTMLData co = makeParsedHTMLData("https://example.com/page", titles, empty_vec,
                                           empty_links, empty_vec, "");

    co.parsed_html_owned.min_shingles_hash = 9876543210ULL;
    co.data.data.set_dist_from_seed(42);
    co.data.data.set_has_robots_file(true);
    co.data.data.set_has_sitemap_file(true);

    alignas(PreCrawlData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    // The StoredLinkView should have been constructed from the buffer
    assert(view.data.data != nullptr);
    assert(view.data.data->dist_from_seed() == 42);
    assert(view.data.data->has_robots_file() == true);
    assert(view.data.data->has_sitemap_file() == true);
    assert(view.data.link == Self::string_view("example.com/page"));

    // Check min_shingles_hash matches
    assert(view.min_shingles_hash == 9876543210ULL);

    cout << "testParsedHTMLDataViewReadsStoredLinkDataAndShingles passed\n";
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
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

    alignas(PreCrawlData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);
    assert(view.links.size() == 1);
    // LinkCodec strips "https://" so the view should show stripped URL
    assert(view.links[0].URL == Self::string_view("www.google.com/search"));

    cout << "testLinkUrlEncoding passed\n";
}

// -----------------------------------------------------------------------
// HtmlParser -> ParsedHTMLData -> ParsedHTMLDataView Integration
// -----------------------------------------------------------------------

void testHtmlParserIntegrationBasic() {
    Self::string html(
        "<html>\n"
        "<head>\n"
        "    <title>hello world</title>\n"
        "    <base href=\"https://base.org/\">\n"
        "    <meta charset=\"UTF-8\">\n"
        "    <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
        "</head>\n"
        "<body>\n"
        "    <h1>Welcome to the test page</h1>\n"
        "    <p>This is a <b>bold</b> paragraph with <i>italic</i> and <u>underlined</u> "
        "text.</p>\n"
        "    <div>\n"
        "        <a href=\"https://example.com/page\">click me</a>\n"
        "        <a href=\"http://another.com/\">another link</a>\n"
        "    </div>\n"
        "    <ul>\n"
        "        <li>Item 1</li>\n"
        "        <li>Item 2</li>\n"
        "        <li>Item 3</li>\n"
        "    </ul>\n"
        "    <footer>Footer content here</footer>\n"
        "    Some words here and more words to increase the length of the HTML.\n"
        "    Even more text to ensure the parser has plenty to process.\n"
        "</body>\n"
        "</html>");
    HtmlParser hp(html, 10);
    assert(hp.valid);

    ParsedHTMLData co{
        .data = StoredLink{{1, false, false}, "https://seed.com"},
        .parsed_html_owned = hp,
    };

    uint32_t enc_size = co.encodingSize();
    alignas(PreCrawlData) char buf[8192];
    uint32_t written = co.write(buf, buf + sizeof(buf));
    assert(written == enc_size);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    assert(view.titleWords.size() == hp.titleWords.size());
    for (size_t i = 0; i < hp.titleWords.size(); ++i) {
        assert(view.titleWords[i] ==
               Self::string_view(hp.titleWords[i].data(), hp.titleWords[i].size()));
    }

    assert(view.words.size() == hp.words.size());
    for (size_t i = 0; i < hp.words.size(); ++i) {
        assert(view.words[i] == Self::string_view(hp.words[i].data(), hp.words[i].size()));
    }

    assert(view.links.size() == hp.links.size());
    for (size_t i = 0; i < hp.links.size(); ++i) {
        auto stripped_url = hp.links[i].URL;
        size_t offset = 0;
        if (stripped_url.size() >= 8 && memcmp(stripped_url.data(), "https://", 8) == 0) {
            offset = 8;
        } else if (stripped_url.size() >= 7 && memcmp(stripped_url.data(), "http://", 7) == 0) {
            offset = 7;
        }
        assert(view.links[i].URL ==
               Self::string_view(stripped_url.data() + offset, stripped_url.size() - offset));

        assert(view.links[i].anchorText.size() == hp.links[i].anchorText.size());
        for (size_t j = 0; j < hp.links[i].anchorText.size(); ++j) {
            assert(view.links[i].anchorText[j] ==
                   Self::string_view(hp.links[i].anchorText[j].data(),
                                     hp.links[i].anchorText[j].size()));
        }
    }

    assert(view.base == Self::string_view(hp.base.data(), hp.base.size()));

    assert(view.data.data != nullptr);
    assert(view.data.data->dist_from_seed() == 1);
    assert(view.data.data->has_robots_file() == false);
    assert(view.data.data->has_sitemap_file() == false);
    assert(view.data.link == Self::string_view("seed.com"));

    assert(view.min_shingles_hash == hp.min_shingles_hash);
    cout << "testHtmlParserIntegrationBasic passed\n";
}

void testHtmlParserIntegrationComprehensive() {
    Self::string html(
        "<html>\n"
        "<head>\n"
        "    <title>Comprehensive Test Page for Search Engine Project!</title>\n"
        "    <base href=\"https://www.comprehensive-base.com/\">\n"
        "</head>\n"
        "<body>\n"
        "    <p>Welcome to our comprehensive test page. This page contains a variety of "
        "elements.</p>\n"
        "    <div>\n"
        "        Here is a link: <a "
        "href=\"https://www.external-link.org/resource?id=123\">external resource</a>\n"
        "        And another link with no anchor text: <a href=\"http://no-anchor.com/test\"></a>\n"
        "    </div>\n"
        "    <footer>\n"
        "        And a relative link based on our base tag: <a href=\"/relative/path\">click here "
        "for more</a>\n"
        "        Some trailing words to ensure shingling and random sampling get hit if the buffer "
        "is large enough.\n"
        "        Repeat words repeat words repeat words repeat words repeat words repeat words "
        "repeat words repeat words.\n"
        "    </footer>\n"
        "</body>\n"
        "</html>");
    HtmlParser hp(html, 10);
    assert(hp.valid);

    ParsedHTMLData co{
        .data = StoredLink{{63, true, false}, "https://seed.com/comprehensive"},
        .parsed_html_owned = hp,
    };

    uint32_t enc_size = co.encodingSize();
    char *buf = new char[65536]; // Use a large buffer

    uint32_t written = co.write(buf, buf + 65536);
    assert(written == enc_size);
    assert(written > 0);

    ParsedHTMLDataView view = ParsedHTMLDataView::read(buf, buf + written);

    assert(view.titleWords.size() == hp.titleWords.size());
    for (size_t i = 0; i < hp.titleWords.size(); ++i) {
        assert(view.titleWords[i] ==
               Self::string_view(hp.titleWords[i].data(), hp.titleWords[i].size()));
    }

    assert(view.words.size() == hp.words.size());
    for (size_t i = 0; i < hp.words.size(); ++i) {
        assert(view.words[i] == Self::string_view(hp.words[i].data(), hp.words[i].size()));
    }

    assert(view.links.size() == hp.links.size());
    for (size_t i = 0; i < hp.links.size(); ++i) {
        auto stripped_url = hp.links[i].URL;
        size_t offset = 0;
        if (stripped_url.size() >= 8 && memcmp(stripped_url.data(), "https://", 8) == 0) {
            offset = 8;
        } else if (stripped_url.size() >= 7 && memcmp(stripped_url.data(), "http://", 7) == 0) {
            offset = 7;
        }
        assert(view.links[i].URL ==
               Self::string_view(stripped_url.data() + offset, stripped_url.size() - offset));

        assert(view.links[i].anchorText.size() == hp.links[i].anchorText.size());
        for (size_t j = 0; j < hp.links[i].anchorText.size(); ++j) {
            assert(view.links[i].anchorText[j] ==
                   Self::string_view(hp.links[i].anchorText[j].data(),
                                     hp.links[i].anchorText[j].size()));
        }
    }

    assert(view.base == Self::string_view(hp.base.data(), hp.base.size()));

    assert(view.data.data != nullptr);
    assert(view.data.data->dist_from_seed() == 63);
    assert(view.data.data->has_robots_file() == true);
    assert(view.data.data->has_sitemap_file() == false);
    assert(view.data.link == Self::string_view("seed.com/comprehensive"));

    assert(view.min_shingles_hash == hp.min_shingles_hash);

    delete[] buf;
    cout << "testHtmlParserIntegrationComprehensive passed\n";
}

void testHtmlParserExtractsMetaDescription() {
    Self::string html("<html><head>"
                      "<meta name=\"description\" content=\"this is a description\">"
                      "<title>Example</title>"
                      "</head><body>"
                      "Body content. "
                      "Here is some more text to make the HTML longer. "
                      "Adding even more content to ensure the parser considers this HTML valid. "
                      "Lorem ipsum dolor sit amet, consectetur adipiscing elit. "
                      "Sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. "
                      "Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut "
                      "aliquip ex ea commodo consequat. "
                      "Duis aute irure dolor in reprehenderit in voluptate velit esse cillum "
                      "dolore eu fugiat nulla pariatur. "
                      "Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia "
                      "deserunt mollit anim id est laborum. "
                      "</body></html>");

    HtmlParser hp(html, 3);
    assert(hp.valid);
    assert(hp.description.size() == 4);
    assert(hp.description[0] == Self::string_view("this"));
    assert(hp.description[1] == Self::string_view("is"));
    assert(hp.description[2] == Self::string_view("a"));
    assert(hp.description[3] == Self::string_view("description"));

    cout << "testHtmlParserExtractsMetaDescription passed\n";
}

void testHtmlParserExtractsLongMetaDescriptionWithTags() {
    Self::string html(
        "<html><head>"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
        "<meta property=\"og:description\" content=\"this long description includes crawling "
        "indexing ranking snippets and retrieval signals for realistic parser validation in "
        "integration tests\">"
        "<title>Example Long Description</title>"
        "</head>"
        "<body>"
        "<header><nav><ul><li>home</li><li>docs</li><li>about</li></ul></nav></header>"
        "<main>"
        "  <section><article><h1>search engine page</h1><p>bodyonlytoken appears in body text "
        "only.</p></article></section>"
        "  <aside><blockquote>extra structure for parser walk</blockquote></aside>"
        "  <div><a href=\"https://example.org/docs\"><strong>read</strong> <em>more</em></a></div>"
        "  <pre><code>int x = 1;</code></pre>"
        "  <form><label>query</label><input type=\"text\" name=\"q\"></form>"
        "</main>"
        "<footer><small>footer text</small></footer>"
        "</body></html>");

    HtmlParser hp(html, 10);
    assert(hp.valid);

    assert(hp.description.size() == 18);
    assert(hp.description[0] == Self::string_view("this"));
    assert(hp.description[1] == Self::string_view("long"));
    assert(hp.description[2] == Self::string_view("description"));
    assert(hp.description[8] == Self::string_view("and"));
    assert(hp.description[17] == Self::string_view("tests"));

    for (const auto &w : hp.description) {
        assert(w != Self::string_view("bodyonlytoken"));
    }

    cout << "testHtmlParserExtractsLongMetaDescriptionWithRichTags passed\n";
}

// -----------------------------------------------------------------------
// DiskQueue -> DiskQueueViewer round-trip test
// Creates HtmlParser objects, pushes them as ParsedHTMLData into a
// DiskQueue (which writes to /tmp), reads back via DiskQueueViewer
// as ParsedHTMLDataView, and compares every field against the originals.
// -----------------------------------------------------------------------

static void rmTmpFolder(const string &folder) {
    DIR *dir = opendir(folder.c_str());
    if (!dir)
        return;
    struct dirent *ent;
    while ((ent = readdir(dir)) != nullptr) {
        string name = ent->d_name;
        if (name != "." && name != "..")
            unlink((folder + "/" + name).c_str());
    }
    closedir(dir);
    rmdir(folder.c_str());
}

void testDiskQueueViewerRoundTrip(const std::string &tmp) {
    rmTmpFolder(tmp);
    mkdir(tmp.c_str(), 0755);

    // 1) Create HtmlParser objects with varying content
    Self::string html1(
        "<html><head><title>hello world</title><base href=\"https://base.org/\"></head>"
        "<body>"
        "<a href=\"https://example.com/page\">click me</a> some words here. "
        "Here is a list: <ul>"
        "   <li>Item 1</li><li>Item 2</li><li>Item 3</li><li>Item 4</li><li>Item 5</li>"
        "   <li>Item 6</li><li>Item 7</li><li>Item 8</li><li>Item 9</li><li>Item 10</li>"
        "</ul>"
        "Some more text to make this HTML longer. "
        "Even more words to ensure the length exceeds 200 characters. "
        "Adding a paragraph: <p>This is a paragraph with <b>bold</b> and <i>italic</i> text. "
        "It also contains <a href=\"https://another-link.com\">another link</a> and more "
        "content.</p>"
        "</body></html>");
    Self::string html2("<html><head><title>complex page title here</title></head>"
                       "<body>"
                       "<a href=\"https://link1.org/x\">anchor one</a>"
                       "<a href=\"https://link2.net/y\">anchor two</a>"
                       " body words go here. "
                       "<div>"
                       "<h1>"
                       "<p>Paragraph one with some text. Paragraph two with more text. "
                       "Here is a <a href=\"https://link3.com/z\">third link</a> for testing. </p>"
                       "Let's add a list: <ol>"
                       "<li>Alpha</li><li>Beta</li><li>Gamma</li><li>Delta</li><li>Epsilon</li>"
                       "</ol>"
                       "</h1>"
                       "</div>"
                       "Extra words to ensure the HTML is long enough for the test. "
                       "More and more filler content to exceed 200 characters.</body></html>");
    Self::string html3(
        "<html><head><title>third page</title>"
        "<base href=\"https://third-base.com/\"></head>"
        "<body>"
        "just some text for page three. "
        "Adding more content: <section>"
        "<h1>Section Title</h1>"
        "<p>Section paragraph with enough words to make this HTML string long enough. "
        "Including a <a href=\"https://third-link.com\">third link</a> and some "
        "<em>emphasized</em> text.</p>"
        "</section>"
        "<h2>    subheading    </h2>"
        "<h4>    subheading    </h4>"
        "Some trailing words to ensure the length is sufficient for the parser.</body></html>");

    HtmlParser hp1(html1, 10), hp2(html2, 10), hp3(html3, 10);
    assert(hp1.valid && hp2.valid && hp3.valid);

    ParsedHTMLData co1{.data = StoredLink{{3, true, false}, "https://seed.com/p1"},
                       .parsed_html_owned = hp1};
    ParsedHTMLData co2{.data = StoredLink{{7, false, true}, "https://seed.com/p2"},
                       .parsed_html_owned = hp2};
    ParsedHTMLData co3{.data = StoredLink{{42, true, true}, "https://seed.com/p3"},
                       .parsed_html_owned = hp3};

    // 2) Push into DiskQueue — this serializes to disk
    {
        DiskQueue<ParsedHTMLData, uint32_t> q(Self::string(tmp.c_str()));
        q.push(co1);
        q.push(co2);
        q.push(co3);
    }

    // 3) Read back via DiskQueueViewer (same as index_threads.cpp)
    DiskQueueViewer<ParsedHTMLDataView, uint32_t> viewer(
        Self::string((tmp + "/chunk_0000000.dat").c_str()));

    auto stripScheme = [](const Self::string &url) -> Self::string_view {
        if (url.size() >= 8 && memcmp(url.data(), "https://", 8) == 0)
            return Self::string_view(url.data() + 8, url.size() - 8);
        if (url.size() >= 7 && memcmp(url.data(), "http://", 7) == 0)
            return Self::string_view(url.data() + 7, url.size() - 7);
        return Self::string_view(url.data(), url.size());
    };

    auto compare = [&](const ParsedHTMLDataView &v, const HtmlParser &hp, uint8_t dist, bool robots,
                       bool sitemap, uint32_t num_header_tags, const Self::string &url) {
        assert(v.data.data != nullptr);
        assert(v.data.data->dist_from_seed() == dist);
        assert(v.data.data->has_robots_file() == robots);
        assert(v.data.data->has_sitemap_file() == sitemap);
        assert(v.num_header_tags == num_header_tags);
        assert(v.data.link == stripScheme(url));
        assert(v.min_shingles_hash == hp.min_shingles_hash);

        assert(v.titleWords.size() == hp.titleWords.size());
        for (size_t i = 0; i < hp.titleWords.size(); ++i)
            assert(v.titleWords[i] ==
                   Self::string_view(hp.titleWords[i].data(), hp.titleWords[i].size()));

        assert(v.description.size() == hp.description.size());
        for (size_t i = 0; i < hp.description.size(); ++i)
            assert(v.description[i] ==
                   Self::string_view(hp.description[i].data(), hp.description[i].size()));

        assert(v.links.size() == hp.links.size());
        for (size_t i = 0; i < hp.links.size(); ++i) {
            assert(v.links[i].URL == stripScheme(hp.links[i].URL));
            assert(v.links[i].anchorText.size() == hp.links[i].anchorText.size());
            for (size_t j = 0; j < hp.links[i].anchorText.size(); ++j)
                assert(v.links[i].anchorText[j] ==
                       Self::string_view(hp.links[i].anchorText[j].data(),
                                         hp.links[i].anchorText[j].size()));
        }

        assert(v.words.size() == hp.words.size());
        for (size_t i = 0; i < hp.words.size(); ++i)
            assert(v.words[i] == Self::string_view(hp.words[i].data(), hp.words[i].size()));

        assert(v.base == Self::string_view(hp.base.data(), hp.base.size()));
    };

    // 4) Compare each DiskQueueViewer entry against its original HtmlParser
    auto e1 = viewer.getNext();
    assert(e1.has_value());
    compare(e1.value(), hp1, 3, true, false, 0, Self::string("https://seed.com/p1"));

    auto e2 = viewer.getNext();
    assert(e2.has_value());
    compare(e2.value(), hp2, 7, false, true, 1, Self::string("https://seed.com/p2"));

    auto e3 = viewer.getNext();
    assert(e3.has_value());
    compare(e3.value(), hp3, 42, true, true, 3, Self::string("https://seed.com/p3"));

    assert(!viewer.getNext().has_value());

    // 5) Cleanup
    rmTmpFolder(tmp);
    cout << "testDiskQueueViewerRoundTrip passed\n";
}

// -----------------------------------------------------------------------
// DiskQueue -> DiskQueueViewer multi-chunk test
// Pushes enough ParsedHTMLData objects to force DiskQueue to write multiple files (chunks).
// Verifies round-trip correctness for all entries.
// -----------------------------------------------------------------------
void testDiskQueueViewerMultiChunk(const std::string &tmp) {
    rmTmpFolder(tmp);

    // Use a large HTML string to ensure each entry is big
    std::string base_html =
        "<html><head><title>Big Test Page</title><base href=\"https://base.org/\"></head>"
        "<body>"
        "<a href=\"https://example.com/page\">click me</a> some words here. "
        "Here is a list: <ul>"
        "   <li>Item 1</li><li>Item 2</li><li>Item 3</li><li>Item 4</li><li>Item 5</li>"
        "   <li>Item 6</li><li>Item 7</li><li>Item 8</li><li>Item 9</li><li>Item 10</li>"
        "</ul>"
        "Some more text to make this HTML longer. "
        "Even more words to ensure the length exceeds 200 characters. "
        "Adding a paragraph: <p>This is a paragraph with <b>bold</b> and <i>italic</i> text. "
        "It also contains <a href=\"https://another-link.com\">another link</a> and more "
        "content.</p>"
        "</body></html>";

    // Estimate how many entries are needed to exceed one chunk (file)
    // DiskQueue chunk size is typically 1MB, but may be smaller in tests; use 150 entries for
    // safety
    const int num_entries = 1000;
    std::vector<HtmlParser> parsers;
    std::vector<ParsedHTMLData> entries;
    for (int i = 0; i < num_entries; ++i) {
        // Make each HTML unique by adding the index
        Self::string html(base_html + std::to_string(i));
        parsers.emplace_back(html, 10);
        assert(parsers.back().valid);
        entries.push_back(ParsedHTMLData{
            .data = StoredLink{{static_cast<uint8_t>(i % 64), (i % 2) == 0, (i % 3) == 0},
                               "https://seed.com/p" + std::to_string(i) + std::to_string(i)},
            .parsed_html_owned = parsers.back()});
    }
    // try with various diskQueue sizes
    for (int i = 3; i < 20; ++i) {
        mkdir(tmp.c_str(), 0755);
        // Push all entries into DiskQueue
        {
            DiskQueue<ParsedHTMLData, uint32_t> q(Self::string(tmp.c_str()), base_html.size() * i);
            for (const auto &entry : entries) {
                q.push(entry);
            }
        }

        // Read back all entries via DiskQueueViewer (iterate all chunk files)
        Self::vector<ParsedHTMLDataView> views;
        std::vector<std::unique_ptr<DiskQueueViewer<ParsedHTMLDataView, uint32_t>>> viewers;
        int chunk_idx = 0;
        while (true) {
            std::string chunk_path = tmp + "/chunk_" + (chunk_idx < 10 ? "000000" : "00000") +
                                     std::to_string(chunk_idx) + ".dat";
            FILE *f = fopen(chunk_path.c_str(), "rb");
            if (!f)
                break;
            fclose(f);
            viewers.emplace_back(std::make_unique<DiskQueueViewer<ParsedHTMLDataView, uint32_t>>(
                Self::string(chunk_path.c_str())));
            auto &viewer = *viewers.back();
            while (true) {
                auto v = viewer.getNext();
                if (!v.has_value())
                    break;
                views.emplaceBack(std::move(v.value()));
            }
            ++chunk_idx;
        }
        assert((int)views.size() == num_entries);

        // Compare all fields for each entry
        for (int i = 0; i < num_entries; ++i) {
            const auto &v = views[i];
            const auto &hp = parsers[i];
            const auto &orig = entries[i];
            // Check link fields
            auto stripScheme = [](const Self::string &url) -> Self::string_view {
                if (url.size() >= 8 && memcmp(url.data(), "https://", 8) == 0)
                    return Self::string_view(url.data() + 8, url.size() - 8);
                if (url.size() >= 7 && memcmp(url.data(), "http://", 7) == 0)
                    return Self::string_view(url.data() + 7, url.size() - 7);
                return Self::string_view(url.data(), url.size());
            };
            assert(v.data.data != nullptr);
            assert(v.data.data->dist_from_seed() == orig.data.data.dist_from_seed());
            assert(v.data.data->has_robots_file() == orig.data.data.has_robots_file());
            assert(v.data.data->has_sitemap_file() == orig.data.data.has_sitemap_file());
            assert(v.data.link == stripScheme(orig.data.link));
            assert(v.min_shingles_hash == hp.min_shingles_hash);

            assert(v.titleWords.size() == hp.titleWords.size());
            for (size_t j = 0; j < hp.titleWords.size(); ++j)
                assert(v.titleWords[j] ==
                       Self::string_view(hp.titleWords[j].data(), hp.titleWords[j].size()));

            assert(v.description.size() == hp.description.size());
            for (size_t j = 0; j < hp.description.size(); ++j)
                assert(v.description[j] ==
                       Self::string_view(hp.description[j].data(), hp.description[j].size()));

            assert(v.links.size() == hp.links.size());
            for (size_t j = 0; j < hp.links.size(); ++j) {
                assert(v.links[j].URL == stripScheme(hp.links[j].URL));
                assert(v.links[j].anchorText.size() == hp.links[j].anchorText.size());
                for (size_t k = 0; k < hp.links[j].anchorText.size(); ++k)
                    assert(v.links[j].anchorText[k] ==
                           Self::string_view(hp.links[j].anchorText[k].data(),
                                             hp.links[j].anchorText[k].size()));
            }

            assert(v.words.size() == hp.words.size());
            for (size_t j = 0; j < hp.words.size(); ++j)
                assert(v.words[j] == Self::string_view(hp.words[j].data(), hp.words[j].size()));

            assert(v.base == Self::string_view(hp.base.data(), hp.base.size()));
        }
        rmTmpFolder(tmp);
    }
    rmTmpFolder(tmp);
    cout << "testDiskQueueViewerMultiChunk passed\n";
}

void testHtmlBuggy() { Self::string(); }

// -----------------------------------------------------------------------
// main
// -----------------------------------------------------------------------

int main(int argc, char **argv) {
    // Allow user to specify a base temp directory for disk-backed tests
    std::string base_tmp = "/tmp";
    if (argc > 1)
        base_tmp = argv[1];
    std::string dqv_dir = base_tmp + "/test_parsed_html_dqv";
    std::string dqv_multi_dir = base_tmp + "/test_parsed_html_dqv_multi";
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
    testParsedHTMLDataViewReadsStoredLinkDataAndShingles();
    testViewsPointIntoBuffer();
    testLinkUrlEncoding();

    // HtmlParser integration
    testHtmlParserIntegrationBasic();
    testHtmlParserIntegrationComprehensive();
    testHtmlParserExtractsMetaDescription();
    testHtmlParserExtractsLongMetaDescriptionWithTags();

    // DiskQueue -> DiskQueueViewer round-trip

    testDiskQueueViewerRoundTrip(dqv_dir);

    // Multi-chunk test
    testDiskQueueViewerMultiChunk(dqv_multi_dir);

    cout << "\nAll parsed_html_data tests passed!\n";
    return 0;
}
