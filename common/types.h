#pragma once

#include "string_lib/StringLib.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <ostream>

// with ~2000 words per page, a 100k index chunk will be 200M words, well within 4B
// uint32_t should suffice for WordPosition
using WordPosition = uint32_t;
using Fileoffset = std::size_t; // index chunk size might be > 4GB so we keep as size_t
using DocumentNumber = uint32_t;

constexpr uint16_t HTTPS_LEN = 8; // https:// (8)
constexpr uint16_t HTTP_LEN = 7;  // http:// (7)

// TODO: We need to populate top level domains in their correct tiers
const Self::vector<Self::string> s_tier_domains = {".gov", ".edu", ".int",
                                                   ".mil"}; // these domains have restricted access
const Self::vector<Self::string> a_tier_domains = {".net", ".com", ".org"};
const Self::vector<Self::string> b_tier_domains = {};
const Self::vector<Self::string> c_tier_domains = {};
const Self::vector<Self::string> d_tier_domains = {};
const Self::vector<Self::vector<Self::string>> domain_tier_list = {
    s_tier_domains, a_tier_domains, b_tier_domains, c_tier_domains, d_tier_domains};

// TODO: PLEASE SANITY CHECK THESE CONSTANTS
const float MAX_DIST_ALLOWED = 50;
const float MAX_URL_LENGTH_ALLOWED = 100;
const float MAX_TIERS = 5;
//Note: We should probably only index links that aren't nested too deep in the web server's directory
const float MAX_NESTING_ALLOWED = 10;

enum class TokenType : char {
    Url = '#',
    Title = '@',
    AnchorText = '$',
    EndOfDoc = '%',
};

enum class LinkTierList : int { S_tier = 0, A_tier, B_tier, C_tier, D_tier, Valid_Count, Discard };

LinkTierList get_domain_tierlist(Self::string &domain) {
    for (size_t i = 0; i < domain_tier_list.size(); ++i) {
        for (size_t j = 0; j < domain_tier_list[i].size(); ++j) {
            if (domain == domain_tier_list[i][j]) {
                return static_cast<LinkTierList>(i);
            }
        }
    }

    return LinkTierList::C_tier;
}

inline LinkTierList generateRandomTier() {
    uint16_t number = rand() % 100;
    /*
    Adjust probabilities as needed
    Current probabilities are:
    S-tier: 35%
    A-tier: 25%
    B-tier: 20%
    C-tier: 15%
    D-tier: 5%
    */
    if (number < 35) {
        return LinkTierList::S_tier;
    }
    if (number < 60) {
        return LinkTierList::A_tier;
    }
    if (number < 80) {
        return LinkTierList::B_tier;
    }
    if (number < 95) {
        return LinkTierList::C_tier;
    }
    return LinkTierList::D_tier;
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
concept Data = requires(T p, const char *buf, char *out, const char *end) {
    { T::read(buf) } -> std::same_as<T>;
    { p.write(out, end) } -> std::same_as<uint16_t>;
    { p.encodingSize() } -> std::same_as<uint16_t>;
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

    LinkTierList getLinkTier() const { return generateRandomTier(); } // TODO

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

    // Probably temporary solution until PageObject is ironed out
    // Currently filled in by contraint solver
    WordPosition first_word_pos = 0;
    WordPosition end_doc_pos = 0;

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
    const static float seedlist_weight = 0.75;
    const static float url_length_weight = 0.3;
    const static float tld_tier_weight = 0.4;
    const static float resource_nest_weight = 0.5;
    const static float non_alphanum_weight = -0.5;

    uint8_t dist_from_seed;        // normalize on max hops allowed
    uint8_t url_length;            // higher is worse
    LinkTierList tld_tier;         // lower tier is worse, .gov, .edu = s-tier, .com = a-tier, etc
    uint8_t resource_nest_measure; // more nesting = worse, measured by seeing how many '/' are in
                                   // the resource path
    uint8_t non_alphanum_chars; // more special chars = worse, measured by going through the url and
                                // matching against ascii ranges

    static PreCrawlData read(const char *buf) { return {static_cast<uint8_t>(*buf)}; }

    uint16_t write(char *buf, const char *end) const {
        if (buf + 1 > end) {
            return 0;
        }
        *buf = dist_from_seed;
        return sizeof(dist_from_seed);
    }

    float score() {

        return (seedlist_weight * (dist_from_seed / MAX_DIST_ALLOWED) +
                url_length_weight * (url_length / MAX_URL_LENGTH_ALLOWED) +
                tld_tier_weight * ((MAX_TIERS - static_cast<uint8_t>(tld_tier)) / MAX_TIERS) +
                resource_nest_weight *
                    ((MAX_NESTING_ALLOWED - resource_nest_measure) / MAX_NESTING_ALLOWED) +
                non_alphanum_weight * non_alphanum_chars);
    }

    uint16_t encodingSize() const { return sizeof(dist_from_seed); }

    friend std::ostream &operator<<(std::ostream &os, const PreCrawlData &p) {
        os << "Distance: " << static_cast<int>(p.dist_from_seed);
        return os;
    }
};

struct StaticRankingData {
    uint8_t dist_from_seed;
    bool has_robots_file;  // robots.txt => better maintained domain => probably also gets crawlers
    bool has_sitemap_file; // same logic with robots.txt
    uint16_t title_words_len;            // too short or too long => bad
    uint16_t num_special_chars_in_title; // !!!! is clickbait but 1 or 2 commas is ok
    uint16_t num_numbers_in_title;       // 1 or 2 good, too many and its clickbaity
    float HTML_to_words_ratio;           // higher means more spam, less info
    float unique_to_total_words_ratio;   // low => repeated words => bad
    // TODO: add more, target about 10-15 total?
    // inappropriate words, number of incoming links?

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

    friend std::ostream &operator<<(std::ostream &os, const StaticRankingData &p) {
        os << "dist=" << static_cast<int>(p.dist_from_seed) << ", has_robots=" << p.has_robots_file
           << ", has_sitemap=" << p.has_sitemap_file << ", title_words_len=" << p.title_words_len
           << ", num_special_chars_in_title=" << p.num_special_chars_in_title
           << ", HTML_to_words_ratio=" << p.HTML_to_words_ratio
           << ", unique_to_total_words_ratio=" << p.unique_to_total_words_ratio;
        return os;
    }
};

using DiscoveredLink = LinkData<PreCrawlData>;
using IndexedLink = LinkData<StaticRankingData>;
using IndexedLinkView = LinkDataView<StaticRankingData>;