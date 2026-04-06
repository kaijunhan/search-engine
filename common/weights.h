#pragma once

// Weights for static scoring:
constexpr float PRE_SEEDLIST_WEIGHT = 0.75;
constexpr float URL_LENGTH_WEIGHT = 0.3;
constexpr float TLD_TIER_WEIGHT = 0.4;
constexpr float RESOURCE_NEST_WEIGHT = 0.5;
constexpr float NON_ALPHANUM_WEIGHT = -0.5;
constexpr float NON_ASCII_WEIGHT = -0.5;
constexpr float QUERY_SIZE_WEIGHT = -0.5;
constexpr float BAD_PERCENT_ENCODING_WEIGHT = -0.5;
constexpr float POST_SEEDLIST_WEIGHT = 0.75;
constexpr float ROBOTS_WEIGHT = 0.4;
constexpr float SITEMAP_WEIGHT = 0.4;
constexpr float HTML_WORDS_WEIGHT = 0.4;
constexpr float UNIQUE_TOTAL_WEIGHT = 0.4;
constexpr float NUM_INCOMING_WEIGHT = 0.4;
constexpr float NUM_OUTGOING_WEIGHT = 0.4;
constexpr float TITLE_LENGTH_WEIGHT = 0.4;
constexpr float DESC_TAG_WEIGHT = 0.4;
constexpr float RELEVANCE_WEIGHT = 0.4;

// weights for BM25 scoring
constexpr float k = 1.5;
constexpr float b = 0.75;

// weights for dynamic ranking
constexpr float DISTANCE_SCORE_WEIGHT = 0.4;
constexpr float EXACT_PHRASE_WEIGHT = 25;
constexpr float IN_ORDER_WEIGHT = 15;

// weights for total scoring
constexpr float STATIC_WEIGHT = 0.3;
constexpr float DYNAMIC_WEIGHT = 0.9;