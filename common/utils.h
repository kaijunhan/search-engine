#pragma once

#include "types.h"
#include "weights.h"
#include <cmath>
#include <cstdint>

inline const float calc_linkdata_score(uint8_t url_length, LinkTierList tld_tier,
                                       uint8_t resource_nest_measure, uint8_t non_ascii_chars,
                                       uint8_t non_alphanum_chars, uint8_t query_size,
                                       uint8_t bad_percent_encoded) {
    if (resource_nest_measure > MAX_NESTING_ALLOWED) {
        return 0.0f;
    }
    return URL_LENGTH_WEIGHT * (MAX_URL_LENGTH_ALLOWED - url_length) +
           TLD_TIER_WEIGHT *
               (static_cast<float>(LinkTierList::Valid_Count) - static_cast<float>(tld_tier)) +
           RESOURCE_NEST_WEIGHT * (MAX_NESTING_ALLOWED - resource_nest_measure) +
           NON_ALPHANUM_WEIGHT * non_alphanum_chars + NON_ASCII_WEIGHT * non_ascii_chars +
           QUERY_SIZE_WEIGHT * query_size + BAD_PERCENT_ENCODING_WEIGHT * bad_percent_encoded;
}

inline const float calc_static_ranking_score(uint8_t dist_from_seed, bool has_robots,
                                             bool has_sitemap, float HTML_to_words,
                                             uint16_t num_incoming, float link_density,
                                             float two_shingle_score, float three_shingle_score,
                                             uint8_t title_length, uint8_t desc_length,
                                             float gzip_ratio, uint16_t banned_freq) {
    return STATIC_DATA_WEIGHT *
           (INDEXED_SEEDLIST_WEIGHT * ((MAX_DIST_ALLOWED - dist_from_seed)) +
            ROBOTS_WEIGHT * has_robots + SITEMAP_WEIGHT * has_sitemap +
            HTML_WORDS_WEIGHT * HTML_to_words + NUM_INCOMING_WEIGHT * log10(num_incoming + 1) +
            LINK_DENSITY_WEIGHT * std::min(link_density, IDEAL_LINK_DENSITY) +
            TWO_SHINGLE_WEIGHT * two_shingle_score + THREE_SHINGLE_WEIGHT * three_shingle_score +
            TITLE_LENGTH_WEIGHT * (-0.003f * pow(title_length - IDEAL_TITLE_LENGTH, 2) + 1) +
            DESC_TAG_WEIGHT * (-0.0006f * pow(desc_length - IDEAL_DESC_LENGTH, 2) + 1) +
            GZIP_RATIO_WEIGHT * gzip_ratio + BANNED_WORDS_WEIGHT * banned_freq);
}

const float MAX_PRECRAWL_SCORE = PRE_SEEDLIST_WEIGHT * MAX_DIST_ALLOWED;
const float MAX_POSTCRAWL_SCORE = MAX_PRECRAWL_SCORE + ROBOTS_WEIGHT + SITEMAP_WEIGHT;

// TODO: fix the magic numbers according to constants that are reflective of real world scenario
const float MAX_STATIC_RANKING_SCORE =
    calc_static_ranking_score(0, true, true, 0, IDEAL_NUM_INCOMING_LINKS, IDEAL_LINK_DENSITY, 1, 1,
                              0, IDEAL_DESC_LENGTH, 1, 0);

// a good link is smtg like "https://science.nasa.gov/earth/"
const float MAX_LINKDATA_SCORE = calc_linkdata_score(31, LinkTierList::S_tier, 2, 0, 0, 0, 0);

inline LinkTierList generatePrecrawlTier(uint32_t score) {
    static const auto max_score = MAX_LINKDATA_SCORE + MAX_PRECRAWL_SCORE;
    if (score < static_cast<uint32_t>(0.05f * max_score)) {
        return LinkTierList::Discard;
    }
    if (score < static_cast<uint32_t>(0.30f * max_score)) {
        return LinkTierList::D_tier;
    }
    if (score < static_cast<uint32_t>(0.55f * max_score)) {
        return LinkTierList::C_tier;
    }
    if (score < static_cast<uint32_t>(0.70f * max_score)) {
        return LinkTierList::B_tier;
    }
    if (score < static_cast<uint32_t>(0.75f * max_score)) {
        return LinkTierList::A_tier;
    }
    return LinkTierList::S_tier;
}

inline LinkTierList generatePostCrawlTier(uint32_t score) {
    static const auto max_score = MAX_LINKDATA_SCORE + MAX_POSTCRAWL_SCORE;
    if (score < static_cast<uint32_t>(0.05f * max_score)) {
        return LinkTierList::Discard;
    }
    if (score < static_cast<uint32_t>(0.40f * max_score)) {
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

inline LinkTierList generateStaticIndexTier(uint32_t score) {
    static const auto max_score = MAX_LINKDATA_SCORE + MAX_STATIC_RANKING_SCORE;
    if (score < static_cast<uint32_t>(0.05f * max_score)) {
        return LinkTierList::Discard;
    }
    if (score < static_cast<uint32_t>(0.35f * max_score)) {
        return LinkTierList::D_tier;
    }
    if (score < static_cast<uint32_t>(0.50f * max_score)) {
        return LinkTierList::C_tier;
    }
    if (score < static_cast<uint32_t>(0.70f * max_score)) {
        return LinkTierList::B_tier;
    }
    if (score < static_cast<uint32_t>(0.90f * max_score)) {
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
