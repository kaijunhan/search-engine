#include "types.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>

using namespace std;

// -----------------------------------------------------------------------
// LinkCodec tests
// -----------------------------------------------------------------------

void testLinkCodecWriteHttps() {
    Self::string link("https://example.com/path");
    char buf[256];
    const char *end = buf + sizeof(buf);
    uint16_t written = LinkCodec::write(link, buf, end);
    assert(written == link.size() - HTTPS_LEN);
    assert(memcmp(buf, "example.com/path", written) == 0);
    cout << "testLinkCodecWriteHttps passed\n";
}

void testLinkCodecWriteHttp() {
    Self::string link("http://example.com");
    char buf[256];
    const char *end = buf + sizeof(buf);
    uint16_t written = LinkCodec::write(link, buf, end);
    assert(written == link.size() - HTTP_LEN);
    assert(memcmp(buf, "example.com", written) == 0);
    cout << "testLinkCodecWriteHttp passed\n";
}

void testLinkCodecWriteBufferTooSmall() {
    Self::string link("https://example.com/path");
    char buf[5];
    const char *end = buf + sizeof(buf);
    uint16_t written = LinkCodec::write(link, buf, end);
    assert(written == 0);
    cout << "testLinkCodecWriteBufferTooSmall passed\n";
}

void testLinkCodecRead() {
    const char *stripped = "example.com/path";
    Self::string result = LinkCodec::read(stripped, static_cast<uint16_t>(strlen(stripped)));
    assert(result == "https://example.com/path");
    cout << "testLinkCodecRead passed\n";
}

void testLinkCodecRoundTrip() {
    Self::string original("https://example.com/some/deep/path?q=1");
    char buf[256];
    const char *end = buf + sizeof(buf);
    uint16_t written = LinkCodec::write(original, buf, end);
    assert(written > 0);
    Self::string restored = LinkCodec::read(buf, written);
    assert(restored == original);
    cout << "testLinkCodecRoundTrip passed\n";
}

void testLinkCodecEncodingSize() {
    Self::string https_link("https://example.com");
    assert(LinkCodec::encodingSize(https_link) == 11); // "example.com"
    Self::string http_link("http://example.com");
    assert(LinkCodec::encodingSize(http_link) == 11);
    cout << "testLinkCodecEncodingSize passed\n";
}

void testLinkCodecHostnameFromFullLink() {
    Self::string link("https://example.com/path/to/page");
    Self::string_view host = LinkCodec::hostname(link);
    assert(host.size() == 11);
    assert(memcmp(host.data(), "example.com", 11) == 0);
    cout << "testLinkCodecHostnameFromFullLink passed\n";
}

void testLinkCodecHostnameNoPath() {
    Self::string link("https://example.com");
    Self::string_view host = LinkCodec::hostname(link);
    assert(host.size() == 11);
    assert(memcmp(host.data(), "example.com", 11) == 0);
    cout << "testLinkCodecHostnameNoPath passed\n";
}

void testLinkCodecHostnameFromStrippedView() {
    const char *data = "example.com/path";
    Self::string_view stripped(data, strlen(data));
    Self::string_view host = LinkCodec::hostname(stripped);
    assert(host.size() == 11);
    assert(memcmp(host.data(), "example.com", 11) == 0);
    cout << "testLinkCodecHostnameFromStrippedView passed\n";
}

void testLinkCodecHostnameFromStrippedNoPath() {
    const char *data = "example.com";
    Self::string_view stripped(data, strlen(data));
    Self::string_view host = LinkCodec::hostname(stripped);
    assert(host.size() == 11);
    assert(memcmp(host.data(), "example.com", 11) == 0);
    cout << "testLinkCodecHostnameFromStrippedNoPath passed\n";
}

// -----------------------------------------------------------------------
// PreCrawlData tests
// -----------------------------------------------------------------------

void testPreCrawlDataReadWrite() {
    PreCrawlData p{42, false, false};
    char buf[16];
    const char *end = buf + sizeof(buf);
    uint16_t written = p.write(buf, end);
    assert(written == sizeof(uint8_t));
    PreCrawlData p2 = PreCrawlData::read(buf, end);
    assert(p2.dist_from_seed() == 42);
    cout << "testPreCrawlDataReadWrite passed\n";
}

void testPreCrawlDataEncodingSize() {
    PreCrawlData p{0, false, false};
    assert(p.encodingSize() == sizeof(uint8_t));
    cout << "testPreCrawlDataEncodingSize passed\n";
}

void testPreCrawlDataWriteBufferTooSmall() {
    PreCrawlData p{1, false, false};
    char buf[1];
    // end == buf means 0 bytes available
    uint16_t written = p.write(buf, buf);
    assert(written == 0);
    cout << "testPreCrawlDataWriteBufferTooSmall passed\n";
}

// -----------------------------------------------------------------------
// StaticRankingData tests
// -----------------------------------------------------------------------

void testStaticRankingDataReadWrite() {
    StaticRankingData s{};
    s.precrawl_data.set_dist_from_seed(3);
    s.precrawl_data.set_has_robots_file(true);
    s.precrawl_data.set_has_sitemap_file(false);
    s.HTML_to_words_ratio = 3.5f;
    s.unique_to_total_words_ratio = 0.8f;

    char buf[64];
    const char *end = buf + sizeof(buf);
    uint16_t written = s.write(buf, end);
    assert(written == sizeof(StaticRankingData));

    StaticRankingData s2 = StaticRankingData::read(buf, end);
    assert(s2.precrawl_data.dist_from_seed() == 3);
    assert(s2.precrawl_data.has_robots_file() == true);
    assert(s2.precrawl_data.has_sitemap_file() == false);
    assert(abs(s2.HTML_to_words_ratio - 3.5f) < 1e-6f);
    assert(abs(s2.unique_to_total_words_ratio - 0.8f) < 1e-6f);
    cout << "testStaticRankingDataReadWrite passed\n";
}

void testStaticRankingDataEncodingSize() {
    StaticRankingData s{};
    assert(s.encodingSize() == sizeof(StaticRankingData));
    cout << "testStaticRankingDataEncodingSize passed\n";
}

void testStaticRankingDataWriteBufferTooSmall() {
    StaticRankingData s{};
    char buf[4]; // way too small
    uint16_t written = s.write(buf, buf + sizeof(buf));
    assert(written == 0);
    cout << "testStaticRankingDataWriteBufferTooSmall passed\n";
}

// -----------------------------------------------------------------------
// LinkData<PreCrawlData> (DiscoveredLink) tests
// -----------------------------------------------------------------------

void testDiscoveredLinkWriteRead() {
    DiscoveredLink dl{PreCrawlData(5, false, false), "https://example.com/page"};
    char buf[256];
    const char *end = buf + sizeof(buf);
    uint16_t written = dl.write(buf, end);
    assert(written > 0);
    assert(written == dl.encodingSize());

    DiscoveredLink dl2 = DiscoveredLink::read(buf, buf + written);
    assert(dl2.data.dist_from_seed() == 5);
    assert(dl2.link == "https://example.com/page");
    cout << "testDiscoveredLinkWriteRead passed\n";
}

void testDiscoveredLinkEncodingSize() {
    DiscoveredLink dl{PreCrawlData(1, false, false), "https://example.com"};
    uint16_t size = dl.encodingSize();
    // data(1) + link_len(2) + stripped_link(11) = 14, aligned to alignof(PreCrawlData)=1 => 14
    assert(size == 1 + 2 + 11);
    cout << "testDiscoveredLinkEncodingSize passed\n";
}

void testDiscoveredLinkWriteBufferTooSmall() {
    DiscoveredLink dl{PreCrawlData(1, false, false), "https://example.com/path"};
    char buf[4]; // too small
    uint16_t written = dl.write(buf, buf + sizeof(buf));
    assert(written == 0);
    cout << "testDiscoveredLinkWriteBufferTooSmall passed\n";
}

void testDiscoveredLinkGetHostname() {
    DiscoveredLink dl{PreCrawlData(0, false, false), "https://test.org/some/path"};
    Self::string_view host = dl.getHostname();
    assert(host.size() == 8);
    assert(memcmp(host.data(), "test.org", 8) == 0);
    cout << "testDiscoveredLinkGetHostname passed\n";
}

void testDiscoveredLinkMultipleSequential() {
    // Write multiple records back-to-back and read them all back
    vector<DiscoveredLink> links;
    for (int i = 0; i < 10; ++i) {
        Self::string url = "https://site" + Self::string(to_string(i).c_str()) + ".com/page";
        links.push_back(DiscoveredLink{PreCrawlData(static_cast<uint8_t>(i), false, false), url});
    }

    char buf[4096];
    const char *end = buf + sizeof(buf);
    char *cursor = buf;
    for (auto &dl : links) {
        uint16_t written = dl.write(cursor, end);
        assert(written > 0);
        cursor += written;
    }

    const char *read_cursor = buf;
    for (int i = 0; i < 10; ++i) {
        DiscoveredLink dl = DiscoveredLink::read(read_cursor, cursor);
        assert(dl.data.dist_from_seed() == static_cast<uint8_t>(i));
        assert(dl.link == links[i].link);
        read_cursor += dl.encodingSize();
    }
    assert(read_cursor == cursor);
    cout << "testDiscoveredLinkMultipleSequential passed\n";
}

// -----------------------------------------------------------------------
// LinkData<StaticRankingData> (IndexedLink) tests
// -----------------------------------------------------------------------

void testIndexedLinkWriteRead() {
    StaticRankingData srd{};
    srd.precrawl_data = PreCrawlData(2, true, true);
    srd.HTML_to_words_ratio = 2.0f;
    srd.unique_to_total_words_ratio = 0.65f;

    IndexedLink il{srd, "https://bigsite.com/article"};
    char buf[512];
    const char *end = buf + sizeof(buf);
    uint16_t written = il.write(buf, end);
    assert(written > 0);
    assert(written == il.encodingSize());

    IndexedLink il2 = IndexedLink::read(buf, buf + written);
    assert(il2.data.precrawl_data.dist_from_seed() == 2);
    assert(il2.data.precrawl_data.has_robots_file() == true);
    assert(il2.data.precrawl_data.has_sitemap_file() == true);
    assert(abs(il2.data.HTML_to_words_ratio - 2.0f) < 1e-6f);
    assert(abs(il2.data.unique_to_total_words_ratio - 0.65f) < 1e-6f);
    assert(il2.link == "https://bigsite.com/article");
    cout << "testIndexedLinkWriteRead passed\n";
}

void testIndexedLinkAlignment() {
    // encodingSize must be a multiple of alignof(StaticRankingData)
    StaticRankingData srd{};
    srd.precrawl_data = PreCrawlData(1, false, false);
    IndexedLink il{srd, "https://a.com/x"};
    uint16_t size = il.encodingSize();
    assert(size % alignof(StaticRankingData) == 0);
    cout << "testIndexedLinkAlignment passed\n";
}

void testIndexedLinkMultipleSequential() {
    vector<IndexedLink> links;
    for (int i = 0; i < 5; ++i) {
        StaticRankingData srd{};
        srd.precrawl_data = PreCrawlData(static_cast<uint8_t>(i), (i % 2 == 0), (i % 3 == 0));
        srd.HTML_to_words_ratio = 1.0f + i * 0.5f;
        srd.unique_to_total_words_ratio = 0.9f - i * 0.1f;
        Self::string url = "https://site" + Self::string(to_string(i).c_str()) + ".example.com/p";
        links.push_back(IndexedLink{srd, url});
    }

    char buf[4096];
    const char *end = buf + sizeof(buf);
    char *cursor = buf;
    for (auto &il : links) {
        uint16_t written = il.write(cursor, end);
        assert(written > 0);
        cursor += written;
    }

    const char *read_cursor = buf;
    for (int i = 0; i < 5; ++i) {
        IndexedLink il = IndexedLink::read(read_cursor, cursor);
        assert(il.data.precrawl_data.dist_from_seed() == static_cast<uint8_t>(i));
        assert(il.data.precrawl_data.has_robots_file() == (i % 2 == 0));
        assert(il.data.precrawl_data.has_sitemap_file() == (i % 3 == 0));
        assert(il.link == links[i].link);
        read_cursor += il.encodingSize();
    }
    assert(read_cursor == cursor);
    cout << "testIndexedLinkMultipleSequential passed\n";
}

// -----------------------------------------------------------------------
// LinkDataView tests
// -----------------------------------------------------------------------

void testDiscoveredLinkView() {
    DiscoveredLink dl{PreCrawlData(7, false, false), "https://viewtest.com/page"};
    char buf[256];
    const char *end = buf + sizeof(buf);
    uint16_t written = dl.write(buf, end);
    assert(written > 0);

    LinkDataView<PreCrawlData> view(buf, buf + written);
    assert(view.data->dist_from_seed() == 7);
    Self::string restored = view.getLink();
    assert(restored == "https://viewtest.com/page");
    cout << "testDiscoveredLinkView passed\n";
}

void testIndexedLinkView() {
    StaticRankingData srd{};
    srd.precrawl_data = PreCrawlData(4, false, true);
    srd.HTML_to_words_ratio = 4.2f;
    srd.unique_to_total_words_ratio = 0.55f;

    IndexedLink il{srd, "https://viewtest2.com/article"};
    // Use aligned buffer for StaticRankingData view
    alignas(StaticRankingData) char buf[512];
    const char *end = buf + sizeof(buf);
    uint16_t written = il.write(buf, end);
    assert(written > 0);

    LinkDataView<StaticRankingData> view(buf, buf + written);
    assert(view.data->precrawl_data.dist_from_seed() == 4);
    assert(view.data->precrawl_data.has_robots_file() == false);
    assert(view.data->precrawl_data.has_sitemap_file() == true);
    assert(abs(view.data->HTML_to_words_ratio - 4.2f) < 1e-6f);
    assert(abs(view.data->unique_to_total_words_ratio - 0.55f) < 1e-6f);
    Self::string restored = view.getLink();
    assert(restored == "https://viewtest2.com/article");
    cout << "testIndexedLinkView passed\n";
}

void testLinkDataViewGetHostname() {
    DiscoveredLink dl{PreCrawlData(0, false, false), "https://hostname-test.org/deep/path"};
    char buf[256];
    uint16_t written = dl.write(buf, buf + sizeof(buf));
    assert(written > 0);

    LinkDataView<PreCrawlData> view(buf, buf + written);
    Self::string_view host = view.getHostname();
    assert(host.size() == 17); // "hostname-test.org"
    assert(memcmp(host.data(), "hostname-test.org", 17) == 0);
    cout << "testLinkDataViewGetHostname passed\n";
}

void testLinkDataViewMultipleSequential() {
    // Write several, then create views over the same buffer
    vector<DiscoveredLink> links;
    for (int i = 0; i < 5; ++i) {
        Self::string url = "https://v" + Self::string(to_string(i).c_str()) + ".com/p";
        links.push_back(DiscoveredLink{PreCrawlData(static_cast<uint8_t>(i), false, false), url});
    }

    char buf[2048];
    char *cursor = buf;
    for (auto &dl : links) {
        uint16_t written = dl.write(cursor, buf + sizeof(buf));
        assert(written > 0);
        cursor += written;
    }

    const char *read_cursor = buf;
    for (int i = 0; i < 5; ++i) {
        LinkDataView<PreCrawlData> view(read_cursor, cursor);
        assert(view.data->dist_from_seed() == static_cast<uint8_t>(i));
        Self::string restored = view.getLink();
        assert(restored == links[i].link);
        // advance by encodingSize of the owning type (same calculation)
        read_cursor += links[i].encodingSize();
    }
    assert(read_cursor == cursor);
    cout << "testLinkDataViewMultipleSequential passed\n";
}

// -----------------------------------------------------------------------
// Padding and alignment tests
// -----------------------------------------------------------------------

void testPaddingBytesAreZero() {
    IndexedLink il{{}, "https://a.com/x"};
    il.data.precrawl_data = PreCrawlData(1, false, false);
    char buf[256];
    memset(buf, 0xFF, sizeof(buf)); // fill with 0xFF to detect padding
    uint16_t written = il.write(buf, buf + sizeof(buf));
    assert(written > 0);

    // The unpadded size
    uint16_t link_size = LinkCodec::encodingSize(il.link);
    uint16_t unpadded = il.data.encodingSize() + sizeof(uint16_t) + link_size;

    // All bytes from unpadded to written should be zero (padding)
    for (uint16_t i = unpadded; i < written; ++i) {
        assert(buf[i] == 0);
    }
    cout << "testPaddingBytesAreZero passed\n";
}

void testAlignmentConsistency() {
    // Every encodingSize should be aligned to alignof(T)
    for (int i = 0; i < 20; ++i) {
        Self::string url = "https://x" + Self::string(to_string(i).c_str()) + ".com/path" +
                           Self::string(to_string(i * 7).c_str());
        StaticRankingData srd{};
        srd.precrawl_data = PreCrawlData(static_cast<uint8_t>(i), false, false);
        IndexedLink il{srd, url};
        uint16_t size = il.encodingSize();
        assert(size % alignof(StaticRankingData) == 0);
    }
    cout << "testAlignmentConsistency passed\n";
}

// -----------------------------------------------------------------------
// LinkCodec view test
// -----------------------------------------------------------------------

void testLinkCodecView() {
    const char *data = "example.com/path";
    Self::string_view v = LinkCodec::view(data, static_cast<uint16_t>(strlen(data)));
    assert(v.size() == strlen(data));
    assert(v.data() == data); // should point to same memory
    cout << "testLinkCodecView passed\n";
}

// -----------------------------------------------------------------------
// Edge cases
// -----------------------------------------------------------------------

void testLongUrl() {
    // Build a URL that's moderately long but within uint16_t range
    Self::string url("https://long-domain-name.example.com/");
    for (int i = 0; i < 50; ++i) {
        url += "segment" + Self::string(to_string(i).c_str()) + "/";
    }
    DiscoveredLink dl{PreCrawlData(1, false, false), url};
    char buf[4096];
    uint16_t written = dl.write(buf, buf + sizeof(buf));
    assert(written > 0);

    DiscoveredLink dl2 = DiscoveredLink::read(buf, buf + written);
    assert(dl2.data.dist_from_seed() == 1);
    assert(dl2.link == url);
    cout << "testLongUrl passed\n";
}

void testMinimalUrl() {
    // Shortest valid https URL
    DiscoveredLink dl{PreCrawlData(0, false, false), "https://a.b"};
    char buf[256];
    uint16_t written = dl.write(buf, buf + sizeof(buf));
    assert(written > 0);

    DiscoveredLink dl2 = DiscoveredLink::read(buf, buf + written);
    assert(dl2.link == "https://a.b");
    cout << "testMinimalUrl passed\n";
}

void testWriteReadPreservesAllDistValues() {
    char buf[256];
    for (int i = 0; i < MAX_DIST_ALLOWED; ++i) {
        DiscoveredLink dl{PreCrawlData(static_cast<uint8_t>(i), false, false), "https://x.com"};
        uint16_t written = dl.write(buf, buf + sizeof(buf));
        assert(written > 0);
        DiscoveredLink dl2 = DiscoveredLink::read(buf, buf + written);
        assert(dl2.data.dist_from_seed() == static_cast<uint8_t>(i));
    }
    cout << "testWriteReadPreservesAllDistValues passed\n";
}

void testEncodingSizeMatchesWritten() {
    // encodingSize() should always equal the value returned by write()
    vector<Self::string> urls = {
        "https://a.com",
        "https://ab.com/x",
        "https://abc.example.com/longer/path",
        "https://d.org/p?q=1&r=2",
        "http://insecure.net/page",
    };
    for (auto &url : urls) {
        DiscoveredLink dl{PreCrawlData(1, false, false), url};
        char buf[512];
        uint16_t written = dl.write(buf, buf + sizeof(buf));
        assert(written == dl.encodingSize());

        StaticRankingData srd{};
        srd.precrawl_data = PreCrawlData(1, false, false);
        IndexedLink il{srd, url};
        written = il.write(buf, buf + sizeof(buf));
        assert(written == il.encodingSize());
    }
    cout << "testEncodingSizeMatchesWritten passed\n";
}

// -----------------------------------------------------------------------
// toString / operator<< for LinkTierList
// -----------------------------------------------------------------------

void testLinkTierListToString() {
    assert(toString(LinkTierList::S_tier) == "S_tier");
    assert(toString(LinkTierList::A_tier) == "A_tier");
    assert(toString(LinkTierList::B_tier) == "B_tier");
    assert(toString(LinkTierList::C_tier) == "C_tier");
    assert(toString(LinkTierList::D_tier) == "D_tier");
    assert(toString(LinkTierList::Valid_Count) == "ValidCount");
    assert(toString(LinkTierList::Discard) == "Discard");
    cout << "testLinkTierListToString passed\n";
}

// -----------------------------------------------------------------------
// ParsedURL test
// -----------------------------------------------------------------------

void test_basic_https() {
    Self::string url("https://www.google.com/path?query=value");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.service == Self::string_view("https"));
    assert(parsed.host == Self::string_view("www.google.com"));
    assert(parsed.port == Self::string_view("443"));
    assert(parsed.path == Self::string_view("path"));
    assert(parsed.queries == Self::string_view("query=value"));
    printf("test_basic_https passed\n");
}

void test_basic_http() {
    Self::string url("http://example.com/index.html");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.service == Self::string_view("http"));
    assert(parsed.host == Self::string_view("example.com"));
    assert(parsed.port == Self::string_view("80"));
    assert(parsed.path == Self::string_view("index.html"));
    assert(parsed.queries == Self::string_view(""));
    printf("test_basic_http passed\n");
}

void test_explicit_port() {
    Self::string url("https://example.com:8080/resource");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("example.com"));
    assert(parsed.port == Self::string_view("8080"));
    assert(parsed.path == Self::string_view("resource"));
    assert(parsed.queries == Self::string_view(""));
    printf("test_explicit_port passed\n");
}

void test_no_path() {
    Self::string url("https://example.com");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("example.com"));
    assert(parsed.port == Self::string_view("443"));
    assert(parsed.path == Self::string_view(""));
    assert(parsed.queries == Self::string_view(""));
    printf("test_no_path passed\n");
}

void test_no_query() {
    Self::string url("https://example.com/path/to/resource");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.path == Self::string_view("path/to/resource"));
    assert(parsed.queries == Self::string_view(""));
    printf("test_no_query passed\n");
}

void test_multiple_queries() {
    Self::string url("https://example.com/search?q=hello&lang=en&page=2");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.path == Self::string_view("search"));
    assert(parsed.queries == Self::string_view("q=hello&lang=en&page=2"));
    printf("test_multiple_queries passed\n");
}

void test_short_hostname() {
    Self::string url("https://t.co/abc");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("t.co"));
    assert(parsed.path == Self::string_view("abc"));
    printf("test_short_hostname passed\n");
}

void test_malformed_no_scheme() {
    Self::string url("www.google.com/path");
    ParsedUrl parsed(url);
    assert(!parsed.valid);
    printf("test_malformed_no_scheme passed\n");
}

void test_malformed_no_slashes() {
    Self::string url("https:example.com/path");
    ParsedUrl parsed(url);
    assert(!parsed.valid);
    printf("test_malformed_no_slashes passed\n");
}

void test_explicit_port_with_query() {
    Self::string url("http://api.example.com:3000/v1/users?id=42&active=true");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("api.example.com"));
    assert(parsed.port == Self::string_view("3000"));
    assert(parsed.path == Self::string_view("v1/users"));
    assert(parsed.queries == Self::string_view("id=42&active=true"));
    printf("test_explicit_port_with_query passed\n");
}

void test_trailing_slash() {
    Self::string url("https://www.vanderbilt.edu/postdoc/current-opportunities/");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("www.vanderbilt.edu"));
    assert(parsed.path == Self::string_view("postdoc/current-opportunities/"));
    assert(parsed.queries == Self::string_view(""));
    printf("test_trailing_slash passed\n");
}

void test_html_encoded_query() {
    Self::string url("https://fairwayjockey.com/collections/"
                     "golf-clubs?utm_source=golfcom&#038;utm_medium=homepage");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("fairwayjockey.com"));
    assert(parsed.path == Self::string_view("collections/golf-clubs"));
    assert(!parsed.queries.empty());
    printf("test_html_encoded_query passed\n");
}

void test_hyphenated_path() {
    Self::string url("https://www.ntu.edu.sg/news/detail/"
                     "ntu-and-uob-launch-innovation-hub-to-spark-90-start-ups-in-five-years");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("www.ntu.edu.sg"));
    assert(
        parsed.path ==
        Self::string_view(
            "news/detail/ntu-and-uob-launch-innovation-hub-to-spark-90-start-ups-in-five-years"));
    assert(parsed.queries == Self::string_view(""));
    printf("test_hyphenated_path passed\n");
}

void test_html_file_path() {
    Self::string url("https://registrar.berkeley.edu/Registration/feesched.html");
    ParsedUrl parsed(url);
    assert(parsed.valid);
    assert(parsed.host == Self::string_view("registrar.berkeley.edu"));
    assert(parsed.path == Self::string_view("Registration/feesched.html"));
    assert(parsed.queries == Self::string_view(""));
    printf("test_html_file_path passed\n");
}

// -----------------------------------------------------------------------
// main
// -----------------------------------------------------------------------

int main() {
    // LinkCodec
    testLinkCodecWriteHttps();
    testLinkCodecWriteHttp();
    testLinkCodecWriteBufferTooSmall();
    testLinkCodecRead();
    testLinkCodecRoundTrip();
    testLinkCodecEncodingSize();
    testLinkCodecView();
    testLinkCodecHostnameFromFullLink();
    testLinkCodecHostnameNoPath();
    testLinkCodecHostnameFromStrippedView();
    testLinkCodecHostnameFromStrippedNoPath();

    // PreCrawlData
    testPreCrawlDataReadWrite();
    testPreCrawlDataEncodingSize();
    testPreCrawlDataWriteBufferTooSmall();

    // StaticRankingData
    testStaticRankingDataReadWrite();
    testStaticRankingDataEncodingSize();
    testStaticRankingDataWriteBufferTooSmall();

    // DiscoveredLink (LinkData<PreCrawlData>)
    testDiscoveredLinkWriteRead();
    testDiscoveredLinkEncodingSize();
    testDiscoveredLinkWriteBufferTooSmall();
    testDiscoveredLinkGetHostname();
    testDiscoveredLinkMultipleSequential();

    // IndexedLink (LinkData<StaticRankingData>)
    testIndexedLinkWriteRead();
    testIndexedLinkAlignment();
    testIndexedLinkMultipleSequential();

    // LinkDataView
    testDiscoveredLinkView();
    testIndexedLinkView();
    testLinkDataViewGetHostname();
    testLinkDataViewMultipleSequential();

    // Padding & alignment
    testPaddingBytesAreZero();
    testAlignmentConsistency();

    // Edge cases
    testLongUrl();
    testMinimalUrl();
    testWriteReadPreservesAllDistValues();
    testEncodingSizeMatchesWritten();

    // Misc
    testLinkTierListToString();

    // ParsedUrl tests
    test_basic_https();
    test_basic_http();
    test_explicit_port();
    test_no_path();
    test_no_query();
    test_multiple_queries();
    test_short_hostname();
    test_malformed_no_scheme();
    test_malformed_no_slashes();
    test_explicit_port_with_query();
    test_trailing_slash();
    test_html_encoded_query();
    test_hyphenated_path();
    test_html_file_path();
    printf("\nAll ParsedUrl tests passed!\n");

    cout << "All types tests passed!\n";
    return 0;
}
