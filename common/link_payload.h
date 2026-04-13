#pragma once

#include "types.h"
#include "utils.h"
#include "weights.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <ostream>

// extern uint16_t MAX_INCOMING_ALLOWED;
// extern uint16_t MAX_OUTGOING_ALLOWED;

struct PackedData {
    uint8_t packed;

    PackedData() : packed(0) {}
    PackedData(uint8_t dist, bool robots, bool sitemap) {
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
    uint8_t dist_from_seed;

    PreCrawlData() : dist_from_seed(0) {}
    PreCrawlData(uint8_t dist) : dist_from_seed(dist) {}

    static PreCrawlData read(const char *buf, const char *end) {
        assert(buf + sizeof(uint8_t) <= end);
        PreCrawlData d;
        d.dist_from_seed = static_cast<uint8_t>(*buf);
        return d;
    }

    uint8_t write(char *buf, const char *end) const {
        if (buf + 1 > end) {
            return 0;
        }
        *buf = dist_from_seed;
        return 1;
    }

    uint8_t encodingSize() const { return 1; }

    float score() const { return PRE_SEEDLIST_WEIGHT * (MAX_DIST_ALLOWED - dist_from_seed); }

    friend std::ostream &operator<<(std::ostream &os, const PreCrawlData &p) {
        os << "Distance: " << static_cast<int>(p.dist_from_seed);
        return os;
    }
};

struct PostCrawlData {
    PackedData packed;

    PostCrawlData() = default;
    PostCrawlData(uint8_t dist, bool robots, bool sitemap) : packed(dist, robots, sitemap) {
        assert(dist < 64); // only 6 bits to encode
    }

    uint8_t dist_from_seed() const { return packed.dist_from_seed(); }
    void set_dist_from_seed(uint8_t d) { packed.set_dist_from_seed(d); }

    bool has_robots_file() const { return packed.has_robots_file(); }
    void set_has_robots_file(bool v) { packed.set_has_robots_file(v); }

    bool has_sitemap_file() const { return packed.has_sitemap_file(); }
    void set_has_sitemap_file(bool v) { packed.set_has_sitemap_file(v); }

    static PostCrawlData read(const char *buf, const char *end) {
        assert(buf + sizeof(uint8_t) <= end);
        PostCrawlData d;
        d.packed.packed = static_cast<uint8_t>(*buf);
        return d;
    }

    uint8_t write(char *buf, const char *end) const {
        if (buf + 1 > end) {
            return 0;
        }
        *buf = packed.packed;
        return 1;
    }

    uint8_t encodingSize() const { return 1; }

    float score() const {
        return POST_SEEDLIST_WEIGHT * (MAX_DIST_ALLOWED - packed.dist_from_seed()) +
               ROBOTS_WEIGHT * packed.has_robots_file() +
               SITEMAP_WEIGHT * packed.has_sitemap_file();
    }

    friend std::ostream &operator<<(std::ostream &os, const PostCrawlData &p) {
        os << "Distance: " << static_cast<int>(p.dist_from_seed());
        return os;
    }
};

struct alignas(4) StaticRankingData {
    PackedData packed;
    uint8_t desc_length;
    uint8_t title_length;
    // 1B padding here typically
    uint16_t num_incoming_links;
    uint16_t num_outgoing_links;
    uint32_t num_header_tags;          // header (h1-6) imply better structure
    float gzip_to_original_ratio;      // lower -> more compression -> more repeated structures
    float words_to_HTML_ratio;         // higher means more spam, less info
    float unique_to_total_words_ratio; // low => repeated words => bad
    float two_shingle_score; // # 2-shingle hits of body to title / (length of title + body)
    float three_shingle_score;

    // IMPORTANT: Do not change field order, types, or add/remove fields without updating all code
    // that reads/writes this struct to disk. The struct is used for mmap and direct in-memory
    // access, so layout must remain stable. If you change this struct, update the static_assert
    // below and all serialization code.

    static StaticRankingData read(const char *buf, const char *end) {
        StaticRankingData data;
        memcpy(&data, buf, sizeof(StaticRankingData));
        return data;
    }

    uint8_t write(char *buf, const char *end) const {
        if (buf + encodingSize() > end) {
            return 0;
        }
        memcpy(buf, this, sizeof(StaticRankingData));
        return sizeof(StaticRankingData);
    }

    uint8_t encodingSize() const { return sizeof(StaticRankingData); }

    float score() const {
        return calc_static_ranking_score(
            packed.dist_from_seed(), packed.has_robots_file(), packed.has_sitemap_file(),
            words_to_HTML_ratio, unique_to_total_words_ratio,
            std::min(num_incoming_links, MAX_INCOMING_ALLOWED),
            std::min(num_outgoing_links, MAX_OUTGOING_ALLOWED),
            std::min(two_shingle_score, MAX_TWO_SHINGLE_SCORE),
            std::min(three_shingle_score, MAX_THREE_SHINGLE_SCORE), title_length, desc_length, gzip_to_original_ratio);
    }

    friend std::ostream &operator<<(std::ostream &os, const StaticRankingData &p) {
        os << "StaticRankingData{\n"
           << "  dist=" << static_cast<int>(p.packed.dist_from_seed()) << "\n"
           << "  has_robots=" << p.packed.has_robots_file() << "\n"
           << "  has_sitemap=" << p.packed.has_sitemap_file() << "\n"
           << "  desc_length=" << static_cast<int>(p.desc_length) << "\n"
           << "  title_length=" << static_cast<int>(p.title_length) << "\n"
           << "  num_incoming_links=" << p.num_incoming_links << "\n"
           << "  num_outgoing_links=" << p.num_outgoing_links << "\n"
           << "  num_header_tags=" << p.num_header_tags << "\n"
           << "  words_to_HTML_ratio=" << p.words_to_HTML_ratio << "\n"
           << "  unique_to_total_words_ratio=" << p.unique_to_total_words_ratio << "\n"
           << "  two_shingle_score=" << p.two_shingle_score << "\n"
           << "  three_shingle_score=" << p.three_shingle_score << "\n"
           << "}";
        return os;
    }
};

// we want aligned access so we store aligned on disk
static_assert(sizeof(PreCrawlData) == 1);
static_assert(sizeof(PostCrawlData) == 1);
static_assert(sizeof(StaticRankingData) == 32);
static_assert(alignof(StaticRankingData) == 4);
static_assert(sizeof(StaticRankingData) + sizeof(uint8_t) + MAX_URL_LENGTH_ALLOWED <= UINT8_MAX);
static_assert(std::is_trivially_copyable_v<StaticRankingData>);