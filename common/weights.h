#pragma once
#include "file_parser.h"
#include <cstdlib>

inline const char *english_env_path = std::getenv("ENGLISH_WORDS_PATH");
inline const char *english_words =
    english_env_path ? english_env_path : "../storage/english_dictionary.txt";

inline const char *restricted_env_path = std::getenv("RESTRICTED_WORDS_PATH");
inline const char *restricted_words =
    restricted_env_path ? restricted_env_path : "../storage/restricted_words";

inline const char *stopwords_env_path = std::getenv("STOPWORDS_PATH");
inline const char *stopwords =
    restricted_env_path ? restricted_env_path : "../storage/stopwords/stopwords_cleaned_v1";

inline WordsParser words_filter(english_words, restricted_words, stopwords);

// Weights for static scoring:
inline const char *weights_env_path = std::getenv("WEIGHTS_PATH");
inline const char *weights_path = weights_env_path ? weights_env_path : "../storage/weights";
inline WeightParser weight_parser(weights_path);

// links
const float URL_LENGTH_WEIGHT = weight_parser.weights["URL_LENGTH_WEIGHT"];
const float TLD_TIER_WEIGHT = weight_parser.weights["TLD_TIER_WEIGHT"];
const float RESOURCE_NEST_WEIGHT = weight_parser.weights["RESOURCE_NEST_WEIGHT"];
const float NON_ALPHANUM_WEIGHT = weight_parser.weights["NON_ALPHANUM_WEIGHT"];
const float NON_ASCII_WEIGHT = weight_parser.weights["NON_ASCII_WEIGHT"];
const float QUERY_SIZE_WEIGHT = weight_parser.weights["QUERY_SIZE_WEIGHT"];
const float BAD_PERCENT_ENCODING_WEIGHT = weight_parser.weights["BAD_PERCENT_ENCODING_WEIGHT"];

// precrawl
const float PRE_SEEDLIST_WEIGHT = weight_parser.weights["PRE_SEEDLIST_WEIGHT"];

// postcrawl
const float POST_SEEDLIST_WEIGHT = weight_parser.weights["POST_SEEDLIST_WEIGHT"];

// indexed
const float INDEXED_SEEDLIST_WEIGHT = weight_parser.weights["INDEXED_SEEDLIST_WEIGHT"];
const float HTML_WORDS_WEIGHT = weight_parser.weights["HTML_WORDS_WEIGHT"];
const float UNIQUE_TOTAL_WEIGHT = weight_parser.weights["UNIQUE_TOTAL_WEIGHT"];
const float NUM_INCOMING_WEIGHT = weight_parser.weights["NUM_INCOMING_WEIGHT"];
const float LINK_DENSITY_WEIGHT = weight_parser.weights["LINK_DENSITY_WEIGHT"];
const float TITLE_LENGTH_WEIGHT = weight_parser.weights["TITLE_LENGTH_WEIGHT"];
const float DESC_TAG_WEIGHT = weight_parser.weights["DESC_TAG_WEIGHT"];
const float TWO_SHINGLE_WEIGHT = weight_parser.weights["TWO_SHINGLE_WEIGHT"];
const float THREE_SHINGLE_WEIGHT = weight_parser.weights["THREE_SHINGLE_WEIGHT"];
const float GZIP_RATIO_WEIGHT = weight_parser.weights["GZIP_RATIO_WEIGHT"];
const float RESTRICTED_WORDS_WEIGHT = weight_parser.weights["RESTRICTED_WORDS_WEIGHT"];

// shared
const float ROBOTS_WEIGHT = weight_parser.weights["ROBOTS_WEIGHT"];
const float SITEMAP_WEIGHT = weight_parser.weights["SITEMAP_WEIGHT"];

const float LINKDATA_WEIGHT = weight_parser.weights["LINKDATA_WEIGHT"];
const float STATIC_DATA_WEIGHT = weight_parser.weights["STATIC_DATA_WEIGHT"];

// weights for BM25 scoring
const float BM25_k = weight_parser.weights["BM25_k"];
const float BM25_b = weight_parser.weights["BM25_b"];

// weights for span scoring
const uint32_t MAX_SHORT = weight_parser.weights["MAX_SHORT"];
const float MIN_NEAR_TOP = weight_parser.weights["MIN_NEAR_TOP"];
const uint32_t EXACT_WEIGHT = weight_parser.weights["EXACT_WEIGHT"];
const uint32_t INORDER_WEIGHT = weight_parser.weights["INORDER_WEIGHT"];
const uint32_t SHORT_WEIGHT = weight_parser.weights["SHORT_WEIGHT"];
const uint32_t LONG_WEIGHT = weight_parser.weights["LONG_WEIGHT"];
const uint32_t NEARTOP_WEIGHT = weight_parser.weights["NEARTOP_WEIGHT"];
const uint32_t ANCHOR_SPAN_WEIGHT = weight_parser.weights["ANCHOR_SPAN_WEIGHT"];
const uint32_t BODY_SPAN_WEIGHT = weight_parser.weights["BODY_SPAN_WEIGHT"];
const uint32_t TITLE_SPAN_WEIGHT = weight_parser.weights["TITLE_SPAN_WEIGHT"];
const uint32_t URL_SPAN_WEIGHT = weight_parser.weights["URL_SPAN_WEIGHT"];

// weights for total scoring
const uint32_t STATIC_WEIGHT = weight_parser.weights["STATIC_WEIGHT"];
const float BM25_WEIGHT = weight_parser.weights["BM25_WEIGHT"];
const uint32_t SPAN_WEIGHT = weight_parser.weights["SPAN_WEIGHT"];
const uint32_t STATIC_NORMALIZATION = weight_parser.weights["STATIC_NORMALIZATION"];
const float BM25_NORMALIZATION = weight_parser.weights["BM25_NORMALIZATION"];
const uint32_t SPAN_NORMALIZATION = weight_parser.weights["SPAN_NORMALIZATION"];
