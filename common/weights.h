#pragma once

// Weights for static scoring:
constexpr float PRE_SEEDLIST_WEIGHT = 1000;
constexpr float URL_LENGTH_WEIGHT = 550;
constexpr float TLD_TIER_WEIGHT = 2500;
constexpr float RESOURCE_NEST_WEIGHT = 1000;
constexpr float NON_ALPHANUM_WEIGHT = -1000;
constexpr float NON_ASCII_WEIGHT = -500;
constexpr float QUERY_SIZE_WEIGHT = -500;
constexpr float BAD_PERCENT_ENCODING_WEIGHT = -1000;
constexpr float POST_SEEDLIST_WEIGHT = 0.75;
constexpr float ROBOTS_WEIGHT = 500;
constexpr float SITEMAP_WEIGHT = 500;
constexpr float HTML_WORDS_WEIGHT = 0.4;
constexpr float UNIQUE_TOTAL_WEIGHT = 0.4;
constexpr float NUM_INCOMING_WEIGHT = 0.4;
constexpr float NUM_OUTGOING_WEIGHT = 0.4;
constexpr float TITLE_LENGTH_WEIGHT = 0.4;
constexpr float DESC_TAG_WEIGHT = 0.4;
constexpr float RELEVANCE_WEIGHT = 0.4;