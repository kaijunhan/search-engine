#pragma once

#include "hashing_structures/Common.h"
#include "hashing_structures/HashTable.h"
#include "smart_ptr/smart_ptr.h"
#include "string_lib/StringLib.h"
#include <cassert>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <ostream>
#include <random>

// with ~2000 words per page, a 100k index chunk will be 200M words, well within 4B
// uint32_t should suffice for WordPosition
using WordPosition = uint32_t;
using Fileoffset = uint32_t; // index chunk size targetting to be 100-500MB << 4GB, so this is ok
using DocumentNumber = uint32_t;

constexpr uint16_t HTTPS_LEN = 8; // https:// (8)
constexpr uint16_t HTTP_LEN = 7;  // http:// (7)

// TODO: PLEASE SANITY CHECK THESE CONSTANTS
const float MAX_DIST_ALLOWED = 50;
const float MAX_URL_LENGTH_ALLOWED = 100;
// Note: We should probably only index links that aren't nested too deep in the web server's
// directory
const float MAX_NESTING_ALLOWED = 10;

// Weights for static scoring:
static constexpr float SEEDLIST_WEIGHT = 0.75;
static constexpr float URL_LENGTH_WEIGHT = 0.3;
static constexpr float TLD_TIER_WEIGHT = 0.4;
static constexpr float RESOURCE_NEST_WEIGHT = 0.5;
static constexpr float NON_ALPHANUM_WEIGHT = -0.5;

enum class LinkTierList : int { S_tier = 0, A_tier, B_tier, C_tier, D_tier, Valid_Count, Discard };

enum class TokenType : char {
    Url = '#',
    Title = '@',
    AnchorText = '$',
    EndOfDoc = '%',
};

// ==================================
// ==TUNING PARAMETERS FOR STATIC SCORE==
// ==================================
constexpr uint32_t W_DIST_FROM_SEED = 0.30f;
constexpr uint32_t W_HAS_ROBOTS_FILE = 0.10f;
constexpr uint32_t W_HAS_SITEMAP_FILE = 0.05f;
constexpr uint32_t W_HTML_TO_WORDS_RATIO = 0.15f;
constexpr uint32_t W_UNIQUE_TO_TOTAL_RATIO = 0.20f;
constexpr uint32_t W_INCOMING_LINKS = 0.20f;

// ==================================
// ==TUNING PARAMETERS FOR BM25 SCORE==
// ==================================
// k = [1.2, 2.0] (tuning parameter)
// b = [0.75] (tuning parameter)
constexpr uint32_t k = 1.5f;
constexpr uint32_t b = 0.75f;

using DomainTierTable = Self::HashTable<Self::string_view, LinkTierList>;
inline DomainTierTable makeDomainTierTable() {
    static DomainTierTable table(
        [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
        [](const Self::string_view &key) { return strHash(key); }, 128);

    // TODO: add more domains to their tiers
    table[".gov"] = LinkTierList::S_tier;
    table[".edu"] = LinkTierList::S_tier;
    table[".int"] = LinkTierList::S_tier;
    table[".mil"] = LinkTierList::S_tier;

    table[".org"] = LinkTierList::A_tier;
    table[".net"] = LinkTierList::A_tier;
    table[".com"] = LinkTierList::A_tier;
    table[".uk"] = LinkTierList::A_tier;
    table[".ca"] = LinkTierList::A_tier;
    table[".au"] = LinkTierList::A_tier;
    table[".de"] = LinkTierList::A_tier;
    table[".fr"] = LinkTierList::A_tier;
    table[".jp"] = LinkTierList::A_tier;
    table[".ch"] = LinkTierList::A_tier;
    table[".nl"] = LinkTierList::A_tier;
    table[".se"] = LinkTierList::A_tier;

    table[".io"] = LinkTierList::B_tier;
    table[".co"] = LinkTierList::B_tier;
    table[".us"] = LinkTierList::B_tier;
    table[".in"] = LinkTierList::B_tier;
    table[".br"] = LinkTierList::B_tier;
    table[".mx"] = LinkTierList::B_tier;
    table[".cn"] = LinkTierList::B_tier;
    table[".ru"] = LinkTierList::B_tier;
    table[".za"] = LinkTierList::B_tier;

    table[".info"] = LinkTierList::C_tier;
    table[".biz"] = LinkTierList::C_tier;
    table[".online"] = LinkTierList::C_tier;
    table[".site"] = LinkTierList::C_tier;
    table[".tech"] = LinkTierList::C_tier;
    table[".store"] = LinkTierList::C_tier;
    table[".xyz"] = LinkTierList::C_tier;
    table[".top"] = LinkTierList::C_tier;

    table[".tk"] = LinkTierList::D_tier;
    table[".ml"] = LinkTierList::D_tier;
    table[".ga"] = LinkTierList::D_tier;
    table[".cf"] = LinkTierList::D_tier;
    table[".gq"] = LinkTierList::D_tier;

    table.Optimize();
    return table;
}
static const DomainTierTable domain_tier_table = makeDomainTierTable();

inline LinkTierList get_domain_tierlist(const Self::string_view domain) {
    auto it = domain_tier_table.Find(domain);
    if (it != nullptr) {
        return it->value;
    }
    return LinkTierList::Discard;
}

inline float calc_precrawl_score(uint8_t dist_from_seed, uint8_t url_length, LinkTierList tld_tier,
                                 uint8_t resource_nest_measure, uint8_t non_alphanum_chars) {

    // Max taken because non_alphanum_chars can make score go negative
    // TODO: PLEASE SANITY CHECK THIS CALCULATION AS WELL
    return std::max(
        0.0f,
        (SEEDLIST_WEIGHT * ((MAX_DIST_ALLOWED - dist_from_seed) / MAX_DIST_ALLOWED) +
         URL_LENGTH_WEIGHT * ((MAX_URL_LENGTH_ALLOWED - url_length) / MAX_URL_LENGTH_ALLOWED) +
         TLD_TIER_WEIGHT *
             ((static_cast<float>(LinkTierList::Valid_Count) - static_cast<uint8_t>(tld_tier)) /
              static_cast<uint8_t>(LinkTierList::Valid_Count)) +
         RESOURCE_NEST_WEIGHT *
             ((MAX_NESTING_ALLOWED - resource_nest_measure) / MAX_NESTING_ALLOWED) +
         NON_ALPHANUM_WEIGHT * non_alphanum_chars));
}

const float MAX_PRECRAWL_SCORE = calc_precrawl_score(0, 0, LinkTierList::S_tier, 0, 0);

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

    // disable all copying/moving -> prevent string_views from becoming stale
    ParsedUrl(const ParsedUrl &) = delete;
    ParsedUrl &operator=(const ParsedUrl &) = delete;
    ParsedUrl(ParsedUrl &&) = delete;
    ParsedUrl &operator=(ParsedUrl &&) = delete;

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
        index += 4; // shortest hostname is smtg like a.ed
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

inline LinkTierList generateTier(float score) {
    float static_score = 1 - score;
    /*
    Adjust probabilities as needed
    Current probabilities are:
    S-tier: 35%
    A-tier: 25%
    B-tier: 20%
    C-tier: 15%
    D-tier: 5%
    */
    if (static_score < .35f) {
        return LinkTierList::S_tier;
    }
    if (static_score < .60f) {
        return LinkTierList::A_tier;
    }
    if (static_score < 80) {
        return LinkTierList::B_tier;
    }
    if (static_score < 95) {
        return LinkTierList::C_tier;
    }
    return LinkTierList::D_tier;
}

inline LinkTierList generateRandomTier() {
    int random_int = std::rand() % static_cast<int>(LinkTierList::Valid_Count);

    LinkTierList random_link = static_cast<LinkTierList>(random_int);

    switch (random_link) {
    case LinkTierList::S_tier:
        return LinkTierList::S_tier;
    case LinkTierList::A_tier:
        return LinkTierList::A_tier;
    case LinkTierList::B_tier:
        return LinkTierList::B_tier;
    case LinkTierList::C_tier:
        return LinkTierList::C_tier;
    case LinkTierList::D_tier:
        return LinkTierList::D_tier;
    default:
        return LinkTierList::Discard;
    }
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
concept Data =
    requires(const T p, const char *buf, char *out, const char *end, const Self::string &link) {
        { T::read(buf) } -> std::same_as<T>;
        { p.write(out, end) } -> std::same_as<uint16_t>;
        { p.encodingSize() } -> std::same_as<uint16_t>;
        { p.score(link) } -> std::same_as<float>;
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
        T data = T::read(buffer);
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
        return generateTier(data.score(link));
    }

    Self::string_view getHostname() const { return LinkCodec::hostname(link); }

    friend std::ostream &operator<<(std::ostream &os, const LinkData &record) {
        os << record.data << ", Link: " << record.link;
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

    friend std::ostream &operator<<(std::ostream &os, const LinkDataView &v) {
        os << *v.data << ", Link: " << v.link;
        return os;
    }
};

struct PreCrawlData {

    uint8_t dist_from_seed;

    static PreCrawlData read(const char *buf) { return {static_cast<uint8_t>(*buf)}; }

    uint16_t write(char *buf, const char *end) const {
        if (buf + 1 > end) {
            return 0;
        }
        *buf = dist_from_seed;
        return sizeof(dist_from_seed);
    }

    uint16_t encodingSize() const { return sizeof(dist_from_seed); }

    float score(const Self::string &link) const {
        ParsedUrl url(link);

        // higher is worse
        uint8_t url_length = url.host.size() + url.path.size() +
                             url.queries.size(); // TODO: this can overflow easily, need to check
        // lower tier is worse, .gov, .edu = s-tier, .com = a-tier, etc
        LinkTierList tld_tier = get_domain_tierlist(url.host);
        // more nesting = worse, measured by seeing how many '/' are in the resource path
        uint8_t resource_nest_measure = 0;
        // more special chars = worse, measured by going through the url and matching against ascii
        // ranges
        uint8_t non_alphanum_chars = 0;

        for (auto c : url.host) {
            if (static_cast<int>(c) >= 128) [[unlikely]] {
                ++non_alphanum_chars;
            }
        }

        for (auto c : url.path) {
            if (static_cast<int>(c) >= 128) [[unlikely]] {
                ++non_alphanum_chars;
            } else if (c == '/') {
                ++resource_nest_measure;
            }
        }

        // normalize over max precrawl score
        return calc_precrawl_score(dist_from_seed, url_length, tld_tier, resource_nest_measure,
                                   non_alphanum_chars) /
               MAX_PRECRAWL_SCORE;
    }

    friend std::ostream &operator<<(std::ostream &os, const PreCrawlData &p) {
        os << "Distance: " << static_cast<int>(p.dist_from_seed);
        return os;
    }
};

struct StaticRankingData {
    uint8_t dist_from_seed;
    bool has_robots_file;  // robots.txt => better maintained domain => probably also gets crawlers
    bool has_sitemap_file; // same logic with robots.txt
    float HTML_to_words_ratio;         // higher means more spam, less info
    float unique_to_total_words_ratio; // low => repeated words => bad
    uint32_t num_incoming_links;
    // TODO: add more, target about 10-15 total?
    // inappropriate words, number of incoming links?

    // domain tier
    // title length
    // achor text to words ratio
    // document length
    // num params in url

    static StaticRankingData read(const char *buf) {
        StaticRankingData data;
        memcpy(&data, buf, sizeof(StaticRankingData));
        return data;
    }

    uint16_t write(char *buf, const char *end) const {
        if (buf + sizeof(StaticRankingData) > end) {
            return 0;
        }
        memcpy(buf, this, sizeof(StaticRankingData));
        return sizeof(StaticRankingData);
    }

    uint16_t encodingSize() const { return sizeof(StaticRankingData); }

    // TODO: fix this, currently random to test writing out across many tiers
    float score(const Self::string &link) const {
        return static_cast<float>(rand() % 100) / 100.0f;
    }

    friend std::ostream &operator<<(std::ostream &os, const StaticRankingData &p) {
        os << "dist=" << static_cast<int>(p.dist_from_seed) << ", has_robots=" << p.has_robots_file
           << ", has_sitemap=" << p.has_sitemap_file
           << ", HTML_to_words_ratio=" << p.HTML_to_words_ratio
           << ", unique_to_total_words_ratio=" << p.unique_to_total_words_ratio;
        return os;
    }
};

using DiscoveredLink = LinkData<PreCrawlData>;
using IndexedLink = LinkData<StaticRankingData>;
using IndexedLinkView = LinkDataView<StaticRankingData>;