#pragma once

#include "../index_config.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "circular_buffer.h"
#include "file_parser.h"
#include "gzip.h"
#include "parsed_html_data.h"
#include "weights.h"
#include <atomic>

inline std::atomic<size_t> safe_create_total{0};
inline std::atomic<size_t> safe_create_rejected{0};

constexpr BoolTable safe_word_char_table = [] {
    BoolTable t{};
    // ASCII alphanumeric: 0-9, A-Z, a-z
    for (unsigned char c = 48; c <= 57; ++c) {
        t.data[c] = true;
    }
    for (unsigned char c = 65; c <= 90; ++c) {
        t.data[c] = true;
    }
    for (unsigned char c = 97; c <= 122; ++c) {
        t.data[c] = true;
    }
    // Punctuation whitelist
    for (unsigned char c : {'.', ',', '!', '?', '\'', '"', '-', '_', ':', ';', '(', ')', '[',
                            ']', '/', '&', '@', '#',  '$', '%', '+', '=', '*', '<', '>', '|'}) {
        {
            t.data[c] = true;
        }
    }
    return t;
}();

// mapping of word -> lowercase/identity for all safe words
constexpr Uint8Table safe_word_lowercase_table = [] {
    Uint8Table t{};
    for (unsigned char c = 48; c <= 57; ++c) {
        t.data[c] = c;
    }
    for (unsigned char c = 65; c <= 90; ++c) {
        t.data[c] = c + 32;
    }
    for (unsigned char c = 97; c <= 122; ++c) {
        t.data[c] = c;
    }
    for (unsigned char c : {'.', ',', '!', '?', '\'', '"', '-', '_', ':', ';', '(', ')', '[',
                            ']', '/', '&', '@', '#',  '$', '%', '+', '=', '*', '<', '>', '|'}) {
        {
            t.data[c] = c;
        }
    }
    return t;
}();

inline void logSafeCreateStats() {
    const auto total = safe_create_total.load();
    const auto rejected = safe_create_rejected.load();
    if (total == 0) {
        return;
    }
    SPDLOG_INFO("[safeCreate] rejected={}/{} ({:.2f}%)", rejected, total, 100.0 * rejected / total);
}

inline void appendCodepoint(Self::string &out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.pushBack(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.pushBack(static_cast<char>(0xC0 | (cp >> 6)));
        out.pushBack(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.pushBack(static_cast<char>(0xE0 | (cp >> 12)));
        out.pushBack(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.pushBack(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.pushBack(static_cast<char>(0xF0 | (cp >> 18)));
        out.pushBack(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.pushBack(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.pushBack(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

inline Self::string decodeHtmlEntities(const Self::string_view &sv) {
    bool has_amp = false;
    for (size_t i = 0; i < sv.size(); ++i) {
        if (sv[i] == '&') {
            has_amp = true;
            break;
        }
    }
    if (!has_amp) {
        return Self::string(sv.data(), sv.size());
    }

    Self::string result;
    result.reserve(sv.size());

    for (size_t i = 0; i < sv.size();) {
        if (sv[i] != '&') {
            result.pushBack(sv[i++]);
            continue;
        }

        size_t semi = Self::string_view::npos;
        for (size_t j = i + 1; j < sv.size() && j - i <= 10; ++j) {
            if (sv[j] == ';') {
                semi = j;
                break;
            }
        }

        if (semi == Self::string_view::npos) {
            result.pushBack(sv[i++]);
            continue;
        }

        size_t name_start = i + 1;
        size_t name_len = semi - name_start;

        if (name_len >= 2 && sv[name_start] == '#') {
            uint32_t cp = 0;
            bool valid = true;

            if (sv[name_start + 1] == 'x' || sv[name_start + 1] == 'X') {
                if (name_len < 3) {
                    valid = false;
                }
                for (size_t j = name_start + 2; valid && j < semi; ++j) {
                    char c = sv[j];
                    cp *= 16;
                    if (c >= '0' && c <= '9')
                        cp += c - '0';
                    else if (c >= 'a' && c <= 'f')
                        cp += c - 'a' + 10;
                    else if (c >= 'A' && c <= 'F')
                        cp += c - 'A' + 10;
                    else
                        valid = false;
                }
            } else {
                for (size_t j = name_start + 1; valid && j < semi; ++j) {
                    char c = sv[j];
                    if (c >= '0' && c <= '9')
                        cp = cp * 10 + (c - '0');
                    else
                        valid = false;
                }
            }

            if (valid && cp > 0 && cp <= 0x10FFFF) {
                switch (cp) {
                case 0x2013:
                case 0x2014:
                    result.pushBack('-');
                    break;
                case 0x2018:
                case 0x2019:
                    result.pushBack('\'');
                    break;
                case 0x201C:
                case 0x201D:
                    result.pushBack('"');
                    break;
                case 0x2026:
                    result += "......";
                    break;
                case 0x00A0:
                    result.pushBack(' ');
                    break;
                case 0x00B7:
                case 0x2022:
                    result.pushBack('.');
                    break;
                default:
                    appendCodepoint(result, cp);
                }
                i = semi + 1;
                continue;
            }
        } else if (name_len > 0) {
            const char *name = sv.data() + name_start;
            auto eq = [&](const char *s) -> bool {
                if (name_len != strlen(s))
                    return false;
                for (size_t k = 0; k < name_len; ++k) {
                    if (name[k] != s[k])
                        return false;
                }
                return true;
            };

            bool matched = true;
            if (eq("amp")) {
                result.pushBack('&');
            } else if (eq("lt")) {
                result.pushBack('<');
            } else if (eq("gt")) {
                result.pushBack('>');
            } else if (eq("quot") || eq("rdquo") || eq("ldquo")) {
                result.pushBack('"');
            } else if (eq("apos") || eq("rsquo") || eq("lsquo")) {
                result.pushBack('\'');
            } else if (eq("nbsp")) {
                result.pushBack(' ');
            } else if (eq("ndash") || eq("mdash")) {
                result.pushBack('-');
            } else if (eq("hellip")) {
                result += "...";
            } else {
                uint32_t ecp = 0;
                if (eq("raquo"))
                    ecp = 0xBB;
                else if (eq("laquo"))
                    ecp = 0xAB;
                else if (eq("copy"))
                    ecp = 0xA9;
                else if (eq("reg"))
                    ecp = 0xAE;
                else if (eq("trade"))
                    ecp = 0x2122;
                else if (eq("bull"))
                    ecp = 0x2022;
                else if (eq("middot"))
                    ecp = 0xB7;
                else if (eq("times"))
                    ecp = 0xD7;
                else if (eq("divide"))
                    ecp = 0xF7;

                if (ecp > 0) {
                    appendCodepoint(result, ecp);
                } else {
                    matched = false;
                }
            }

            if (matched) {
                i = semi + 1;
                continue;
            }
        }

        // skip unrecognized entities entirely
        i = semi + 1;
    }

    return result;
}

/**
Safely parses a string for english words
*/
inline Self::string safeCreate(const Self::string_view &sv, char end = '\0') {
    safe_create_total.fetch_add(1, std::memory_order_relaxed);
    auto decoded = decodeHtmlEntities(sv);
    if (decoded.empty() || decoded.size() > 70) {
        safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
        SPDLOG_DEBUG("[safeCreate] reject: empty or too long (size={}) for input: '{}'",
                     decoded.size(), std::string(sv.data(), sv.size()));
        return Self::string();
    }

    Self::string normalized;
    normalized.reserve(decoded.size());
    for (size_t i = 0; i < decoded.size();) {
        unsigned char b0 = static_cast<unsigned char>(decoded[i]);

        // 3-byte UTF-8 sequences (0xE2 ...)
        if (b0 == 0xE2 && i + 2 < decoded.size()) {
            unsigned char b1 = static_cast<unsigned char>(decoded[i + 1]);
            unsigned char b2 = static_cast<unsigned char>(decoded[i + 2]);
            // U+2018, U+2019 (curly single quotes) '
            if (b1 == 0x80 && (b2 == 0x98 || b2 == 0x99)) {
                normalized.pushBack('\'');
                i += 3;
                continue;
            }
            // U+201C, U+201D (curly double quotes) "
            if (b1 == 0x80 && (b2 == 0x9C || b2 == 0x9D)) {
                normalized.pushBack('"');
                i += 3;
                continue;
            }
            // U+2013, U+2014 (en/em dash)
            if (b1 == 0x80 && (b2 == 0x93 || b2 == 0x94)) {
                normalized.pushBack('-');
                i += 3;
                continue;
            }
            // U+2026 (ellipsis)
            if (b1 == 0x80 && b2 == 0xA6) {
                normalized += "...";
                i += 3;
                continue;
            }
            // allow ™
            if (b1 == 0x84 && b2 == 0xA2) { 
                i+=3;
                continue;
            }
        }

        // 2-byte UTF-8: U+00A0 (nbsp) → space
        if (b0 == 0xC2 && i + 1 < decoded.size()) {
            unsigned char b1 = static_cast<unsigned char>(decoded[i + 1]);
            if (b1 == 0xA0) {
                normalized.pushBack(' ');
                i += 2;
                continue;
            }
            // allow ®
            if (b1 == 0xAE) {
                i += 2;
                continue;
            }
        }

        normalized.pushBack(decoded[i]);
        ++i;
    }

    if (normalized.empty()) {
        safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
        return Self::string();
    }

    // trim trailing whitespace
    while (!normalized.empty() && normalized[normalized.size() - 1] == ' ') {
        normalized.popBack();
    }

    // attempt to save any spaces that are leaking into this word
    uint32_t best_start = 0, best_len = 0;
    uint32_t curr_start = 0, curr_len = 0;
    for (uint32_t i = 0; i < normalized.size(); ++i) {
        if (normalized[i] == ' ') {
            if (curr_len > best_len) {
                best_start = curr_start;
                best_len = curr_len;
            }
            curr_start = i + 1;
            curr_len = 0;
        } else {
            ++curr_len;
        }
    }
    if (curr_len > best_len) {
        best_start = curr_start;
        best_len = curr_len;
    }

    if (best_len == 0) {
        safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
        return Self::string();
    }

    Self::string out;
    out.reserve(best_len + (end == '\0' ? 0 : 1));

    bool has_alphanum = false;
    for (size_t i = best_start; i < best_start + best_len; ++i) {
        unsigned char b = static_cast<unsigned char>(normalized[i]);
        if (!safe_word_char_table[b]) {
            safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
            return Self::string();
        }
        if (ascii_alphanum_table[b])
            has_alphanum = true;
        out.pushBack(static_cast<char>(safe_word_lowercase_table[b]));
    }

    if (!has_alphanum && out.size() > 3) {
        safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
        return Self::string();
    }
    if (end != '\0')
        out.pushBack(end);
    return out;
}

class SafeParser {
  public:
    static constexpr uint8_t max_description_words = 50;

    bool valid;
    Self::vector<Self::string> title;
    Self::vector<Self::string> body;
    Self::vector<Self::string> desc;
    Self::vector<Link> outgoing_links;

    IndexedLink link;

    /**
    Parse the html page safely, gathering as much data as possible
    NOTE: not all info is available rn, like num_incoming_links/restricted words in anchors,
    this will be updated later on
    */
    SafeParser(const ParsedHTMLDataView &parsed_object,
               int min_words_in_html = min_number_words_in_html)
        : valid(false), title(), body(), desc(), link(createIndexedLink(parsed_object)),
          min_words(min_words_in_html) {

        if (parsed_object.titleWords.size() + parsed_object.words.size() < min_words) [[unlikely]] {
            return;
        }

        int known_eng_word = 0, unknown_eng_word = 0;

        title.reserve(parsed_object.titleWords.size());
        body.reserve(parsed_object.words.size());
        desc.reserve(max_description_words + 1);

        const auto safeIncr = [](auto &num, auto amount, auto max) {
            if (num <= max - amount) {
                num += amount;
            } else {
                num = max;
            }
        };

        // validate + collect and return early if no valid words

        // parse title
        // NOTE: we rejct the whole doc if title is invalid
        for (auto &w : parsed_object.titleWords) {
            auto clean = safeCreate(w);
            if (clean.empty()) { // no misparsed things
                SPDLOG_DEBUG("[SafeParser] reject: title word misparsed or unsafe: '{}'",
                             std::string(w.data(), w.size()));
                return;
            }
            auto decision = words_filter.getDecision(clean);
            switch (decision) {
            case WordsParserDecision::Unknown: // decr if unknown eng word
                unknown_eng_word++;
                break;
            case WordsParserDecision::Restricted: // restricted words not allowed in titles
                SPDLOG_DEBUG("[SafeParser] reject: restricted word in title: '{}'",
                             std::string(clean.data(), clean.size()));
                return;
            case WordsParserDecision::StopWord: // stop words allowed in titles
                known_eng_word++;
                break;
            case WordsParserDecision::English: // incr if known eng word
                known_eng_word++;
                break;
            }
            title.pushBack(std::move(clean));
        }

        if (title.empty()) {
            return;
        }

        // parse body
        for (const auto &w : parsed_object.words) {
            auto clean = safeCreate(w);
            if (clean.empty()) { // rejects misparsed words
                continue;
            }
            auto decision = words_filter.getDecision(clean);
            switch (decision) {
            case WordsParserDecision::Unknown: // decr if unknown eng word
                unknown_eng_word++;
                break;
            case WordsParserDecision::Restricted:
                safeIncr(link.data.restricted_freq, 1, UINT16_MAX);
                known_eng_word++;
                break;
            case WordsParserDecision::StopWord: // stop words not allowed in body
                known_eng_word++;
                continue;
            case WordsParserDecision::English: // incr if known eng word
                known_eng_word++;
                break;
            }
            body.pushBack(std::move(clean));
        }
        if (body.empty() || body.size() + title.size() < min_words) {
            return;
        }

        // parse description
        const size_t desc_words_to_parse = parsed_object.description.size() > max_description_words
                                               ? max_description_words
                                               : parsed_object.description.size();
        for (size_t i = 0; i < desc_words_to_parse; ++i) {
            const auto &w = parsed_object.description[i];
            auto clean = safeCreate(w);
            if (clean.empty()) {
                SPDLOG_DEBUG(
                    "[SafeParser] reject: description word misparsed or unsafe: '{}' (index={})",
                    std::string(w.data(), w.size()), i);
                desc.pushBack(".....");
                continue;
            }
            auto decision = words_filter.getDecision(clean);
            switch (decision) {
            case WordsParserDecision::Unknown: // decr if unknown eng word
                unknown_eng_word++;
                break;
            case WordsParserDecision::Restricted:
                SPDLOG_DEBUG("[SafeParser] restricted word in description: '{}' (index={})",
                             std::string(clean.data(), clean.size()), i);
                safeIncr(link.data.restricted_freq, 1, UINT16_MAX);
                [[fallthrough]];
            case WordsParserDecision::StopWord:
                [[fallthrough]];
            case WordsParserDecision::English: // incr if known eng word
                known_eng_word++;
                break;
            }
            desc.pushBack(std::move(clean));
        }
        if (parsed_object.description.size() > max_description_words) {
            desc.pushBack("...");
        }

        // push links + anchors
        for (const auto &outgoing_ink : parsed_object.links) {
            Self::vector<Self::string> vec;
            vec.reserve(outgoing_ink.anchorText.size());
            bool drop = false;
            for (size_t ai = 0; ai < outgoing_ink.anchorText.size(); ++ai) {
                const auto &anchors_sv = outgoing_ink.anchorText[ai];
                auto w = safeCreate(anchors_sv);
                if (w.empty()) {
                    SPDLOG_DEBUG("[SafeParser] reject: anchor text misparsed or unsafe: '{}' "
                                 "(link_url='{}', anchor_idx={})",
                                 std::string(anchors_sv.data(), anchors_sv.size()),
                                 std::string(outgoing_ink.URL.data(), outgoing_ink.URL.size()), ai);
                    drop = true;
                    break;
                }
                auto decision = words_filter.getDecision(w);
                switch (decision) {
                case WordsParserDecision::Unknown:
                    unknown_eng_word++;
                    break;
                case WordsParserDecision::Restricted:
                    safeIncr(link.data.restricted_freq, 1, UINT16_MAX);
                    known_eng_word++;
                    break;
                case WordsParserDecision::StopWord: // we allow stop words in anchor
                    known_eng_word++;
                    break;
                case WordsParserDecision::English:
                    known_eng_word++;
                    break;
                }
                vec.pushBack(std::move(w));
            }
            if (drop) {
                SPDLOG_DEBUG("[SafeParser] dropping link due to bad anchor text (url='{}')",
                             std::string(outgoing_ink.URL.data(), outgoing_ink.URL.size()));
                continue;
            }
            outgoing_links.emplaceBack(
                LinkCodec::read(outgoing_ink.URL.data(), outgoing_ink.URL.size()));
            outgoing_links.back().anchorText = std::move(vec);
        }
        size_t total = known_eng_word + unknown_eng_word;
        double ratio = total > 0 ? static_cast<double>(known_eng_word) / total : 0.0;

        valid = ratio >= eng_word_ratio_threshold;

        static thread_local size_t doc_validity_log_counter{0};
        if (++doc_validity_log_counter % 10000 == 0) {
            doc_validity_log_counter = 0;
            SPDLOG_INFO("[SafeParser] 10K sampling, [{}] doc validity: {} (known_eng_word={}, "
                        "unknown_eng_word={}, "
                        "ratio={:.3f}, threshold={:.3f})",
                        link.link.cstr(), valid, known_eng_word, unknown_eng_word, ratio, eng_word_ratio_threshold);
        }
    }

  private:
    uint32_t min_words;

    IndexedLink createIndexedLink(const ParsedHTMLDataView &view) {
        const uint32_t body_words = static_cast<uint32_t>(view.words.size());
        const uint32_t title_words = static_cast<uint32_t>(view.titleWords.size());
        const uint32_t total_words = body_words + title_words;

        IndexedLink link = {
            .data =
                StaticRankingData{
                    .packed = view.data.data->packed,
                    .desc_length = static_cast<uint8_t>(
                        view.description.size() > max_description_words ? max_description_words
                                                                        : view.description.size()),
                    .title_length = 0,    // NOTE: computed below as num chars
                    .restricted_freq = 0, // NOTE: computed in constructor for safe creates
                    .num_incoming_links = 0,
                    .link_density = view.links.size() == 0
                                        ? IDEAL_LINK_DENSITY
                                        : (static_cast<float>(body_words) / view.links.size()),
                    .original_to_gzip_ratio = 0, // computed below
                    .words_to_HTML_ratio =
                        static_cast<float>(total_words / static_cast<double>(view.html_len)),
                    .two_shingle_score = 0,   // computed below
                    .three_shingle_score = 0, // computed below
                },
            .link = view.data.getLink(),
        };
        auto &static_data = link.data;
        assert(total_words >= min_words);

        thread_local GzipSignal gzip;
        gzip.reset();
        size_t words_original_size = 0;

        for (auto &w : view.titleWords) {
            link.data.title_length += w.size();
        }
        const char space = ' ';

        Self::HashTable<uint64_t, float> two_shingles_map(
            [](const uint64_t a, const uint64_t b) { return a == b; },
            [](const uint64_t key) { return key; }, (title_words == 0 ? 1 : title_words) * 2 * 1.5);
        Self::HashTable<uint64_t, float> three_shingles_map(
            [](const uint64_t a, const uint64_t b) { return a == b; },
            [](const uint64_t key) { return key; }, (title_words == 0 ? 1 : title_words) * 2 * 1.5);
        StackCircularBuffer<uint64_t, 3> sliding_window;

        const auto processWords = [&](const Self::vector<Self::string_view> &vec,
                                      const std::function<void(uint64_t)> two_shingle_cb,
                                      const std::function<void(uint64_t)> three_shingle_cb) {
            if (vec.size() < 2)
                return;

            auto feedGzip = [&](Self::string_view w) {
                gzip.feed(w.data(), w.size());
                gzip.feed(&space, 1);
                words_original_size += w.size() + 1;
            };

            feedGzip(vec[0]);
            feedGzip(vec[1]);

            sliding_window.push(strHash(vec[0]));
            sliding_window.push(strHash(vec[1]));

            for (size_t i = 2; i < vec.size(); ++i) {
                const auto &word = vec[i];
                feedGzip(word);
                sliding_window.push(strHash(word));

                // get 2-shingles hash
                auto combined = sliding_window[0];
                hash_combine(combined, sliding_window[1]);
                two_shingle_cb(combined);

                // get 3-shingles hash
                hash_combine(combined, sliding_window[2]);
                three_shingle_cb(combined);

                sliding_window.pop();
            }
            // we missed the last 2-shingle hash
            hash_combine(sliding_window[0], sliding_window[1]);
            two_shingle_cb(sliding_window[0]);
        };

        // go through title words
        if (view.titleWords.size() >= 2) {
            processWords(
                view.titleWords, [&](uint64_t shingle) { two_shingles_map[shingle] = 0; },
                [&](uint64_t shingle) { three_shingles_map[shingle] = 0; });
        } else {
            for (const auto &w : view.titleWords) {
                gzip.feed(w.data(), w.size());
                gzip.feed(&space, 1);
                words_original_size += w.size() + 1;
            }
        }
        sliding_window.clear();

        // go through body words
        processWords(
            view.words,
            [&](uint64_t shingle) {
                if (two_shingles_map.Find(shingle))
                    two_shingles_map[shingle]++;
            },
            [&](uint64_t shingle) {
                if (three_shingles_map.Find(shingle))
                    three_shingles_map[shingle]++;
            });

        size_t words_compressed_size = gzip.finish();
        static_data.original_to_gzip_ratio = words_compressed_size > 0
                                                 ? static_cast<float>(words_original_size) /
                                                       static_cast<float>(words_compressed_size)
                                                 : 1.0f;

        // sum shingle scores
        for (auto it : two_shingles_map) {
            static_data.two_shingle_score += it.value;
        }
        for (auto it : three_shingles_map) {
            static_data.three_shingle_score += it.value;
        }

        static_data.two_shingle_score =
            static_data.two_shingle_score / static_cast<float>(total_words);
        static_data.three_shingle_score =
            static_data.three_shingle_score / static_cast<float>(total_words);

        return link;
    }
};