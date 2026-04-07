
#pragma once

#include "disk_queue/disk_type.h"
#include "hashing_structures/Common.h"
#include "hashing_structures/hashset.h"
#include "smart_ptr/smart_ptr.h"
#include "string_lib/StringLib.h"
#include "utf_encoding/utf8.h"
#include "weights.h"
#include <cassert>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <new>
#include <ostream>

// with ~2000 words per page, a 100k index chunk will be 200M words, well within 4B
// uint32_t should suffice for WordPosition
using WordPosition = uint32_t;
using Fileoffset = uint32_t; // index chunk size targetting to be 100-500MB << 4GB, so this is ok
using DocumentNumber = uint32_t;
constexpr auto L1CacheSize = std::hardware_destructive_interference_size;

constexpr uint16_t HTTPS_LEN = 8; // https:// (8)
constexpr uint16_t HTTP_LEN = 7;  // http:// (7)

////////////// config ////////////////////

static constexpr auto MAX_DIST_ALLOWED = 50;
static constexpr auto MAX_URL_LENGTH_ALLOWED = 100;
// Note: We should probably only index links that aren't nested too deep in the web server's
// directory
static constexpr auto MAX_NESTING_ALLOWED = 10;

//////////////////////////////////////////

enum class LinkTierList : int { S_tier = 0, A_tier, B_tier, C_tier, D_tier, Valid_Count, Discard };

enum class TokenType : char {
    Url = '#',
    Title = '@',
    AnchorText = '$',
    EndOfDoc = '%',
};

using PercentEncodingSet = Self::HashSet<Self::string_view>;

inline const PercentEncodingSet &getPercentEncodingSet() {
    static PercentEncodingSet table = []() {
        PercentEncodingSet t(
            [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
            [](const Self::string_view &key) { return strHash(key); }, 128);

        t.insert("3A"); // ':'
        t.insert("2F"); // '/'
        t.insert("3F"); // '?'
        t.insert("23"); // '#'
        t.insert("5B"); // '['
        t.insert("5D"); // ']'
        t.insert("40"); // '@'
        t.insert("24"); // '!'
        t.insert("21"); // '$'
        t.insert("26"); // '&'
        t.insert("27"); // "'"
        t.insert("28"); // '('
        t.insert("29"); // ')'
        t.insert("2A"); // '*'
        t.insert("2B"); // '+'
        t.insert("2C"); // ','
        t.insert("3B"); // ';'
        t.insert("3D"); // '='
        t.insert("25"); // '%'
        t.insert("20"); // ' '

        t.Optimize();
        return t;
    }();
    return table;
}

static const PercentEncodingSet percent_encoding_set = getPercentEncodingSet();

using DomainTierTable = Self::HashTable<Self::string_view, LinkTierList>;
inline const DomainTierTable &getDomainTierTable() {
    static DomainTierTable table = []() {
        DomainTierTable t(
            [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
            [](const Self::string_view &key) { return strHash(key); }, 128);

        t[".gov"] = LinkTierList::S_tier;
        t[".edu"] = LinkTierList::S_tier;
        t[".int"] = LinkTierList::S_tier;
        t[".mil"] = LinkTierList::S_tier;
        t[".ac.uk"] = LinkTierList::S_tier;
        t[".ac.au"] = LinkTierList::S_tier;

        t[".com"] = LinkTierList::A_tier;
        t[".org"] = LinkTierList::A_tier;
        t[".net"] = LinkTierList::A_tier;
        t[".uk"] = LinkTierList::A_tier;
        t[".ca"] = LinkTierList::A_tier;
        t[".au"] = LinkTierList::A_tier;
        t[".us"] = LinkTierList::A_tier;
        t[".nz"] = LinkTierList::A_tier;
        t[".ie"] = LinkTierList::A_tier;
        t[".co.uk"] = LinkTierList::A_tier;
        t[".com.au"] = LinkTierList::A_tier;
        t[".co.nz"] = LinkTierList::A_tier;

        t[".io"] = LinkTierList::B_tier;
        t[".co"] = LinkTierList::B_tier;
        t[".dev"] = LinkTierList::B_tier;
        t[".app"] = LinkTierList::B_tier;
        t[".ai"] = LinkTierList::B_tier;

        t[".info"] = LinkTierList::C_tier;
        t[".biz"] = LinkTierList::C_tier;
        t[".online"] = LinkTierList::C_tier;
        t[".site"] = LinkTierList::C_tier;
        t[".tech"] = LinkTierList::C_tier;
        t[".store"] = LinkTierList::C_tier;
        t[".xyz"] = LinkTierList::C_tier;
        t[".top"] = LinkTierList::C_tier;
        t[".click"] = LinkTierList::C_tier;
        t[".link"] = LinkTierList::C_tier;

        t.Optimize();
        return t;
    }();
    return table;
}
static const DomainTierTable domain_tier_table = getDomainTierTable();

inline const LinkTierList get_domain_tierlist(const Self::string_view host) {
    auto it = domain_tier_table.Find(host.data() + host.rfind('.'));
    if (it != nullptr) {
        return it->value;
    }
    // unknown TLDs are still crawled, but with lowest priority.
    return LinkTierList::D_tier;
}

// NOTE: this provides the fastest possible lookup time
// other options include std::array, or manually defining all 256 entries
// in release builds std::array and this are probably the same, but here
// we explicitly incur near 0 overhead for [] accesses
struct BoolTable {
    bool data[256];
    constexpr BoolTable() : data{} {}
    __attribute__((always_inline)) constexpr bool operator[](unsigned char c) const {
        return data[c];
    }
};

constexpr auto make_table = [](std::initializer_list<unsigned char> chars) {
    BoolTable t{};
    for (auto c : chars)
        t.data[c] = true;
    return t;
};

// Fast lookup table for ASCII alphanumeric characters (0-9, A-Z, a-z)
constexpr BoolTable ascii_alphanum_table = [] {
    BoolTable t{};
    for (unsigned char c = 48; c <= 57; ++c)
        t.data[c] = true; // 0-9
    for (unsigned char c = 65; c <= 90; ++c)
        t.data[c] = true; // A-Z
    for (unsigned char c = 97; c <= 122; ++c)
        t.data[c] = true; // a-z
    return t;
}();

constexpr float calc_linkdata_score(uint8_t url_length, LinkTierList tld_tier,
                                    uint8_t resource_nest_measure, uint8_t non_ascii_chars,
                                    uint8_t non_alphanum_chars, uint8_t query_size,
                                    uint8_t bad_percent_encoded) {

    // Max taken because non_alphanum_chars can make score go negative
    // TODO: PLEASE SANITY CHECK THIS CALCULATION AS WELL
    return std::max(0.0f, (URL_LENGTH_WEIGHT * ((MAX_URL_LENGTH_ALLOWED - url_length)) +
                           TLD_TIER_WEIGHT * ((static_cast<float>(LinkTierList::Valid_Count) -
                                               static_cast<uint8_t>(tld_tier))) +
                           RESOURCE_NEST_WEIGHT * ((MAX_NESTING_ALLOWED - resource_nest_measure)) +
                           NON_ALPHANUM_WEIGHT * non_alphanum_chars +
                           NON_ASCII_WEIGHT * non_ascii_chars + QUERY_SIZE_WEIGHT * query_size +
                           BAD_PERCENT_ENCODING_WEIGHT * bad_percent_encoded));
}

// TODO: MAKE THIS FUNCTION CORRECT IN REGARDS TO WHETHER A VALUE BEING HIGHER IS WORSE/BETTER
constexpr float calc_postcrawl_score(uint8_t dist_from_seed, bool has_robots, bool has_sitemap,
                                     float HTML_to_words, float unique_to_total,
                                     uint16_t num_incoming, uint16_t num_outgoing, float relevance,
                                     bool base, uint8_t title_length, uint8_t desc_length) {
    return (POST_SEEDLIST_WEIGHT * ((MAX_DIST_ALLOWED - dist_from_seed)) +
            ROBOTS_WEIGHT * has_robots + SITEMAP_WEIGHT * has_sitemap +
            HTML_WORDS_WEIGHT * HTML_to_words + UNIQUE_TOTAL_WEIGHT * unique_to_total +
            NUM_INCOMING_WEIGHT * num_incoming + NUM_OUTGOING_WEIGHT * num_outgoing +
            RELEVANCE_WEIGHT * relevance + TITLE_LENGTH_WEIGHT * title_length +
            DESC_TAG_WEIGHT * desc_length);
}

constexpr float MAX_LINKDATA_SCORE = calc_linkdata_score(0, LinkTierList::S_tier, 0, 0, 0, 0, 0);
constexpr float MAX_PRECRAWL_SCORE = PRE_SEEDLIST_WEIGHT * MAX_DIST_ALLOWED + ROBOTS_WEIGHT +
                                     SITEMAP_WEIGHT; // seed list distance = 0

// TODO: fix the magic numbers according to constants that are reflective of real world scenario
constexpr float MAX_POSTCRAWL_SCORE =
    calc_postcrawl_score(0, true, true, 0, 1, UINT16_MAX, UINT16_MAX, 10000, true, 0, 255);

/*
Adjust probabilities as needed
Current probabilities are:
S-tier: 35%
A-tier: 25%
B-tier: 20%
C-tier: 15%
D-tier: 5%
*/
constexpr float tier_distribution[static_cast<int>(LinkTierList::Valid_Count)] = {0.35, 0.25, 0.20,
                                                                                  0.15, 0.05};

class ParsedUrl {
  public:
    bool valid;
    Self::string_view service;
    Self::string_view host;
    Self::string_view port;
    Self::string_view path; // this path does NOT contain queries
    Self::string_view queries;

    // we use this instead of 5 strings for single allocation (new/delete) speed
    ParsedUrl(const Self::string &url)
        : valid(false), buf(Self::UniquePtr<char[]>::make(url.size() + 1)) {
        memcpy(buf.get(), url.cstr(), url.size() + 1);
        valid = parse(url.size());
    }

    ParsedUrl(const Utf8 *url, size_t len)
        : valid(false), buf(Self::UniquePtr<char[]>::make(len + 1)) {
        memcpy(buf.get(), url, len);
        buf[len] = '\0';
        valid = parse(len);
    }

    // disable all copying -> prevent string_views from becoming stale
    ParsedUrl(const ParsedUrl &) = delete;
    ParsedUrl &operator=(const ParsedUrl &) = delete;

    // moving is ok
    ParsedUrl(ParsedUrl &&) = default;
    ParsedUrl &operator=(ParsedUrl &&) = default;

  private:
    Self::UniquePtr<char[]> buf;

    /**
     * Creates a null-terminated view of each part
     * https://www.google.com:8080/resouceA?query=value
     * servc^       host     ^port^  path  ^  queries
     * these values are replaced with '\0'
     */
    bool parse(size_t url_len) {
        int prev = 0;
        int index = 0;
        // move to first ':'
        for (; buf[index] != '\0' && buf[index] != ':'; ++index) {
        };
        if (buf[index] == '\0') {
            return false;
        }
        service = Self::string_view(&buf[prev], index - prev);
        buf[index++] = '\0'; // replace ':'
        // skip "//"
        if (buf[index] == '/' && buf[index + 1] == '/') {
            index += 2;
        } else {
            return false;
        }
        prev = index;
        index += 3; // shortest hostname is smtg like a.b
        if (index >= url_len) {
            return false;
        }
        // move to either ':' for port, or '/' for path
        for (; buf[index] != '\0' && buf[index] != '/' && buf[index] != ':'; ++index) {
        };

        host = Self::string_view(&buf[prev], index - prev); // null-terminate later

        if (buf[index] == ':') {
            // found port
            buf[index++] = '\0'; // null-terminated host
            prev = index;
            // adv to start of path
            for (; buf[index] != '\0' && buf[index] != '/'; ++index) {
            };
            port = Self::string_view(&buf[prev], index - prev);
        } else {
            // no port, default to https/http
            port = Self::string_view(service.size() >= 5 && service[4] == 's' ? "443" : "80");
        }
        buf[index++] = '\0'; // null-terminate host or port

        if (index >= url_len) {
            // end of url, no path found
            return true;
        }

        prev = index;
        for (; buf[index] != '\0' && buf[index] != '?'; ++index) {
        };
        path = Self::string_view(&buf[prev], index - prev);
        if (index >= url_len) {
            // no qeuries
            return true;
        }
        assert(buf[index] == '?');
        buf[index++] = '\0'; // ? -> '\0'
        prev = index;
        // rest are queries, and is alrdy null-terminated
        queries = Self::string_view(&buf[prev]);
        return true;
    }
};

inline LinkTierList generatePrecrawlTier(uint32_t score) {
    static constexpr auto max_score = MAX_LINKDATA_SCORE + MAX_PRECRAWL_SCORE;

    if (score < static_cast<uint32_t>(0.05f * max_score)) {
        return LinkTierList::Discard;
    }
    if (score < static_cast<uint32_t>(0.45f * max_score)) {
        return LinkTierList::D_tier;
    }
    if (score < static_cast<uint32_t>(0.60f * max_score)) {
        return LinkTierList::C_tier;
    }
    if (score < static_cast<uint32_t>(0.75f * max_score)) {
        return LinkTierList::B_tier;
    }
    if (score < static_cast<uint32_t>(0.90f * max_score)) {
        return LinkTierList::A_tier;
    }
    return LinkTierList::S_tier;
}

inline LinkTierList generatePostcrawlTier(uint32_t score) {
    static constexpr auto max_score = MAX_LINKDATA_SCORE + MAX_POSTCRAWL_SCORE;

    if (score < static_cast<uint32_t>(0.05f * max_score)) {
        return LinkTierList::Discard;
    }
    if (score < static_cast<uint32_t>(0.35f * max_score)) {
        return LinkTierList::D_tier;
    }
    if (score < static_cast<uint32_t>(0.60f * max_score)) {
        return LinkTierList::C_tier;
    }
    if (score < static_cast<uint32_t>(0.80f * max_score)) {
        return LinkTierList::B_tier;
    }
    if (score < static_cast<uint32_t>(0.95f * max_score)) {
        return LinkTierList::A_tier;
    }
    return LinkTierList::S_tier;
}

inline Self::string toString(const LinkTierList &tier) {
    switch (tier) {
    case LinkTierList::S_tier:
        return "S_tier";
    case LinkTierList::A_tier:
        return "A_tier";
    case LinkTierList::B_tier:
        return "B_tier";
    case LinkTierList::C_tier:
        return "C_tier";
    case LinkTierList::D_tier:
        return "D_tier";
    case LinkTierList::Valid_Count:
        return "ValidCount";
    case LinkTierList::Discard:
        return "Discard";
    default:
        return "Unknown";
    }
}

inline std::ostream &operator<<(std::ostream &os, const LinkTierList &tier) {
    os << toString(tier);
    return os;
}

template <typename T>
concept Data = DiskData<T, uint16_t> && requires(const T data) {
    { data.score() } -> std::same_as<float>;
};

/**
 * Single source of truth for URL encoding/decoding to a buffer
 */
namespace LinkCodec {
    inline uint16_t write(const Self::string &link, char *buf, const char *end) {
        const uint16_t prefix = (link.size() > 4 && link[4] == 's') ? HTTPS_LEN : HTTP_LEN;
        const uint16_t len = static_cast<uint16_t>(link.size() - prefix);
        if (buf + len > end)
            return 0;
        std::copy(link.begin() + prefix, link.end(), buf);
        return len;
    }

    inline Self::string read(const char *buf, uint16_t size) {
        Self::string result;
        result.reserve(HTTPS_LEN + size);
        result += "https://";
        result.append(buf, size);
        return result;
    }

    inline Self::string_view view(const char *buf, uint16_t size) { return {buf, size}; }

    inline uint16_t encodingSize(const Self::string &link) {
        const uint16_t prefix = (link.size() > 4 && link[4] == 's') ? HTTPS_LEN : HTTP_LEN;
        return link.size() > prefix ? static_cast<uint16_t>(link.size() - prefix) : 0;
    }

    // Hostname from full link (e.g. "https://example.com/path" -> "example.com")
    inline Self::string_view hostname(const Self::string &link) {
        const uint16_t prefix = (link.size() > 4 && link[4] == 's') ? HTTPS_LEN : HTTP_LEN;
        size_t end = link.find('/', prefix);
        if (end == Self::string::npos)
            end = link.size();
        return {link.cstr() + prefix, end - prefix};
    }

    // Hostname from stripped view (e.g. "example.com/path" -> "example.com")
    inline Self::string_view hostname(const Self::string_view &stripped) {
        size_t slash = stripped.find('/');
        return {stripped.data(), slash == Self::string_view::npos ? stripped.size() : slash};
    }

} // namespace LinkCodec

struct PackedPreCrawl {
    uint8_t packed;

    PackedPreCrawl() : packed(0) {}
    PackedPreCrawl(uint8_t dist, bool robots, bool sitemap) {
        set_dist_from_seed(dist);
        set_has_robots_file(robots);
        set_has_sitemap_file(sitemap);
    }

    uint8_t dist_from_seed() const { return packed & 0x3F; }
    void set_dist_from_seed(uint8_t dist) { packed = (packed & 0xC0) | (dist & 0x3F); }

    bool has_robots_file() const { return (packed >> 6) & 0x01; }
    void set_has_robots_file(bool v) { packed = (packed & 0xBF) | ((v ? 1 : 0) << 6); }

    bool has_sitemap_file() const { return (packed >> 7) & 0x01; }
    void set_has_sitemap_file(bool v) { packed = (packed & 0x7F) | ((v ? 1 : 0) << 7); }
};

struct PreCrawlData {
    PackedPreCrawl packed;

    PreCrawlData() = default;
    PreCrawlData(uint8_t dist, bool robots, bool sitemap) : packed(dist, robots, sitemap) {}

    uint8_t dist_from_seed() const { return packed.dist_from_seed(); }
    void set_dist_from_seed(uint8_t d) { packed.set_dist_from_seed(d); }

    bool has_robots_file() const { return packed.has_robots_file(); }
    void set_has_robots_file(bool v) { packed.set_has_robots_file(v); }

    bool has_sitemap_file() const { return packed.has_sitemap_file(); }
    void set_has_sitemap_file(bool v) { packed.set_has_sitemap_file(v); }

    static PreCrawlData read(const char *buf, const char *end) {
        assert(buf + sizeof(packed) <= end);
        PreCrawlData d;
        d.packed.packed = static_cast<uint8_t>(*buf);
        return d;
    }

    uint16_t write(char *buf, const char *end) const {
        if (buf + 1 > end) {
            return 0;
        }
        *buf = packed.packed;
        return 1;
    }

    uint16_t encodingSize() const { return 1; }

    float score() const {
        return PRE_SEEDLIST_WEIGHT * (MAX_DIST_ALLOWED - dist_from_seed()) +
               ROBOTS_WEIGHT * static_cast<uint32_t>(has_robots_file()) +
               SITEMAP_WEIGHT * static_cast<uint32_t>(has_sitemap_file());
    }

    friend std::ostream &operator<<(std::ostream &os, const PreCrawlData &p) {
        os << "Distance: " << static_cast<int>(p.dist_from_seed())
           << ", has_robots_file: " << p.has_robots_file()
           << ", has_sitemap_file: " << p.has_sitemap_file();
        return os;
    }
};

struct StaticRankingData {
    PreCrawlData precrawl_data;
    uint8_t desc_length;
    uint8_t title_length;
    bool has_base_tag;
    uint16_t num_incoming_links;
    uint16_t num_outgoing_links;
    float HTML_to_words_ratio;         // higher means more spam, less info
    float unique_to_total_words_ratio; // low => repeated words => bad
    float two_shingle_score; // # 2-shingle hits of body to title / (length of title + body)
    float three_shingle_score;

    static StaticRankingData read(const char *buf, const char *end) {
        StaticRankingData data;
        const char *cur = buf;
        data.precrawl_data = PreCrawlData::read(cur, end);
        cur += data.precrawl_data.encodingSize();
        memcpy(&data.desc_length, cur, sizeof(uint8_t));
        cur += sizeof(uint8_t);
        memcpy(&data.title_length, cur, sizeof(uint8_t));
        cur += sizeof(uint8_t);
        memcpy(&data.has_base_tag, cur, sizeof(bool));
        cur += sizeof(bool);
        memcpy(&data.num_incoming_links, cur, sizeof(uint16_t));
        cur += sizeof(uint16_t);
        memcpy(&data.num_outgoing_links, cur, sizeof(uint16_t));
        cur += sizeof(uint16_t);
        memcpy(&data.HTML_to_words_ratio, cur, sizeof(float));
        cur += sizeof(float);
        memcpy(&data.unique_to_total_words_ratio, cur, sizeof(float));
        cur += sizeof(float);
        memcpy(&data.two_shingle_score, cur, sizeof(float));
        cur += sizeof(float);
        memcpy(&data.three_shingle_score, cur, sizeof(float));
        return data;
    }

    uint16_t write(char *buf, const char *end) const {
        char *cur = buf;
        if (cur + precrawl_data.encodingSize() > end)
            return 0;
        uint16_t wrote = precrawl_data.write(cur, end);
        if (wrote == 0)
            return 0;
        cur += wrote;
        if (cur + sizeof(uint8_t) * 2 + sizeof(bool) + sizeof(uint16_t) * 2 + sizeof(float) * 4 >
            end)
            return 0;
        memcpy(cur, &desc_length, sizeof(uint8_t));
        cur += sizeof(uint8_t);
        memcpy(cur, &title_length, sizeof(uint8_t));
        cur += sizeof(uint8_t);
        memcpy(cur, &has_base_tag, sizeof(bool));
        cur += sizeof(bool);
        memcpy(cur, &num_incoming_links, sizeof(uint16_t));
        cur += sizeof(uint16_t);
        memcpy(cur, &num_outgoing_links, sizeof(uint16_t));
        cur += sizeof(uint16_t);
        memcpy(cur, &HTML_to_words_ratio, sizeof(float));
        cur += sizeof(float);
        memcpy(cur, &unique_to_total_words_ratio, sizeof(float));
        cur += sizeof(float);
        memcpy(cur, &two_shingle_score, sizeof(float));
        cur += sizeof(float);
        memcpy(cur, &three_shingle_score, sizeof(float));
        cur += sizeof(float);
        return static_cast<uint16_t>(cur - buf);
    }

    uint16_t encodingSize() const {
        // Account for all fields in the struct, matching the serialization logic
        return precrawl_data.encodingSize() + sizeof(uint8_t) * 2 + sizeof(bool) +
               sizeof(uint16_t) * 2 + sizeof(float) * 4;
    }

    float score() const {
        // TODO: no more title relevancy but have two/three_shingle score
        // need new PostCrawlScore with all the above fields
        return 0.0f;
    }

    friend std::ostream &operator<<(std::ostream &os, const StaticRankingData &p) {
        os << "StaticRankingData{\n"
           << "  dist=" << static_cast<int>(p.precrawl_data.dist_from_seed()) << "\n"
           << "  has_robots=" << p.precrawl_data.has_robots_file() << "\n"
           << "  has_sitemap=" << p.precrawl_data.has_sitemap_file() << "\n"
           << "  desc_length=" << static_cast<int>(p.desc_length) << "\n"
           << "  title_length=" << static_cast<int>(p.title_length) << "\n"
           << "  has_base_tag=" << p.has_base_tag << "\n"
           << "  num_incoming_links=" << p.num_incoming_links << "\n"
           << "  num_outgoing_links=" << p.num_outgoing_links << "\n"
           << "  HTML_to_words_ratio=" << p.HTML_to_words_ratio << "\n"
           << "  unique_to_total_words_ratio=" << p.unique_to_total_words_ratio << "\n"
           << "  two_shingle_score=" << p.two_shingle_score << "\n"
           << "  three_shingle_score=" << p.three_shingle_score << "\n"
           << "}";
        return os;
    }
};

/**
 * Non-owning view into an existing encoded buffer
 * Assumes that buffer outlives this type
 */
template <Data T>
struct LinkDataView {
    const T *data;
    Self::string_view link; // LinkCodec::view of url

    LinkDataView() : data(nullptr), link() {};

    LinkDataView(const char *buffer, const char *end) : data(reinterpret_cast<const T *>(buffer)) {
        assert(buffer && end);
        const uint16_t data_size = data->encodingSize();
        uint16_t link_len;
        memcpy(&link_len, buffer + data_size, sizeof(uint16_t));
        assert(buffer + data_size + sizeof(uint16_t) + link_len <= end);
        link = LinkCodec::view(buffer + data_size + sizeof(uint16_t), link_len);
    }

    Self::string_view getHostname() const { return LinkCodec::hostname(link); }

    Self::string getLink() const {
        return LinkCodec::read(link.data(), static_cast<uint16_t>(link.size()));
    }

    LinkTierList getLinkTier() const {
        return LinkTierList::S_tier;
        if constexpr (std::is_same_v<T, PreCrawlData>) {
            return generatePrecrawlTier(data->score());
        } else if constexpr (std::is_same_v<T, StaticRankingData>) {
            return generatePostcrawlTier(data->score());
        }
        return LinkTierList::Discard;
    }

    friend std::ostream &operator<<(std::ostream &os, const LinkDataView &v) {
        os << *v.data << ", Link: " << v.link;
        return os;
    }
};

/**
Struct to represent data and a link
Encodes and decodes data + link to reduce size when writing/reading to buffer
writes as: [ data ][ link ]
[ data ]: LinkPayload (must have read, write, encodingSize, see concept above)
[ link ]: url encoded by LinkCodec
*/
template <Data T>
struct LinkData {
    T data;
    Self::string link;

    static LinkData read(const char *buffer, const char *end) {
        assert(buffer && end && buffer < end);
        T data = T::read(buffer, end);
        const uint16_t data_size = data.encodingSize();
        // read stored link_len so we don't include padding bytes in the link
        uint16_t link_len;
        memcpy(&link_len, buffer + data_size, sizeof(uint16_t));
        assert(buffer + data_size + sizeof(uint16_t) + link_len <= end);
        return LinkData{std::move(data),
                        LinkCodec::read(buffer + data_size + sizeof(uint16_t), link_len)};
    }

    /**
     * Write encoded data into buffer if possible and return total size in bytes written.
     * Format: [ T data ][ uint16_t link_len ][ char[link_len] ][ pad to alignof(T) ]
     * Padding ensures the next T is always aligned
     */
    uint16_t write(char *buffer, const char *end) const {
        assert(buffer && end);
        const uint16_t size_to_write = encodingSize();
        if (buffer + size_to_write > end) {
            return 0;
        }
        uint16_t offset = data.write(buffer, end);
        if (offset == 0) {
            return 0;
        }
        const uint16_t link_size = LinkCodec::encodingSize(link);
        memcpy(buffer + offset, &link_size, sizeof(uint16_t));
        offset += sizeof(uint16_t);
        offset += LinkCodec::write(link, buffer + offset, end);
        // add zero padding bytes (size_to_write already accounts for alignment)
        memset(buffer + offset, 0, size_to_write - offset);
        return size_to_write;
    }

    uint16_t encodingSize() const {
        const uint16_t link_size = LinkCodec::encodingSize(link);
        if (link_size == 0) {
            return 0; // malformed
        }
        const uint16_t unpadded = data.encodingSize() + sizeof(uint16_t) + link_size;
        const uint16_t align_minus1 = alignof(T) - 1;
        return (unpadded + align_minus1) & ~(align_minus1);
    }

    LinkTierList getLinkTier() const {
        // TODO: this score is normalized, but we may not need that
        if (std::is_same_v<T, PreCrawlData>) {
            return generatePrecrawlTier(score());
        } else if (std::is_same_v<T, StaticRankingData>) {
            return generatePostcrawlTier(score());
        }
        // If we get some random type, just return discard
        return LinkTierList::Discard;
    }

    uint32_t score() const {
        ParsedUrl url(link);

        // higher is worse
        if (!url.valid || url.host.size() + url.path.size() + url.queries.size() > 130) {
            return 0.0f;
        }
        uint8_t url_length = url.host.size() + url.path.size() +
                             url.queries.size(); // TODO: this can overflow easily, need to check
        // lower tier is worse, .gov, .edu = s-tier, .com = a-tier, etc
        LinkTierList tld_tier = get_domain_tierlist(url.host);
        // more nesting = worse, measured by seeing how many '/' are in the resource path
        uint8_t resource_nest_measure = 0;
        // more special chars = worse, measured by going through the url and matching against
        // ascii ranges
        uint8_t non_alphanum_chars = 0;
        uint8_t non_ascii_chars = 0;
        uint8_t num_percent_encode = 0;

        char c;
        char comp_str[3];
        comp_str[2] = 0; // null terminate

        for (size_t i = 0; i < url.host.size(); ++i) {

            while (url.host[i] == '%') {

                if(i > url.host.size() - 3) {
                    break;
                }

                comp_str[0] = url.host[i + 1];
                comp_str[1] = url.host[i + 2];

                /*
                Two cases:
                1.) %xx is not in the percent encoding set at all
                2.) %xx is in the percent encoding set, but is part of a larger UTF8 string
                */

                if (!percent_encoding_set.contains(comp_str) ||
                    (i + 3 < url.host.size() && url.host[i + 3] == '%') ||
                    (3 <= i && url.host[i - 3] == '%')) {
                    num_percent_encode++;
                }
                i += 3;
            }
            c = url.host[i];
            if (static_cast<int>(c) >= 128) [[unlikely]] {
                ++non_ascii_chars;
            } else if (!(ascii_alphanum_table[static_cast<unsigned char>(c)] || c == '.')) {
                ++non_alphanum_chars;
            }
        }

        for (size_t i = 0; i < url.path.size(); ++i) {
            while (url.path[i] == '%') {

                if(i > url.host.size() - 3) {
                    break;
                }
                
                comp_str[0] = url.path[i + 1];
                comp_str[1] = url.path[i + 2];

                if (!percent_encoding_set.contains(comp_str) ||
                    (i + 3 < url.path.size() && url.path[i + 3] == '%') ||
                    (3 <= i && url.path[i - 3] == '%')) {
                    num_percent_encode++;
                }
                i += 3;
            }
            c = url.path[i];
            if (static_cast<int>(c) >= 128) [[unlikely]] {
                ++non_ascii_chars;
            } else if (!ascii_alphanum_table[static_cast<unsigned char>(c)]) {
                if (c == '/') {
                    ++resource_nest_measure;
                } else {
                    ++non_alphanum_chars;
                }
            }
        }

        // normalize over max precrawl score
        return calc_linkdata_score(url_length, tld_tier, resource_nest_measure, non_ascii_chars,
                                   non_alphanum_chars, url.queries.size(), num_percent_encode) +
               data.score();
    }

    Self::string_view getHostname() const { return LinkCodec::hostname(link); }

    friend std::ostream &operator<<(std::ostream &os, const LinkData &record) {
        os << record.data << ", Link: " << record.link;
        return os;
    }
};

using DiscoveredLink = LinkData<PreCrawlData>;
using IndexedLink = LinkData<StaticRankingData>;
using DiscoveredLinkView = LinkDataView<PreCrawlData>;
using IndexedLinkView = LinkDataView<StaticRankingData>;