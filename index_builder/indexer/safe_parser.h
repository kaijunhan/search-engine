#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "circular_buffer.h"
#include "file_parser.h"
#include "gzip.h"
#include "parsed_html_data.h"
#include "weights.h"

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
    for (unsigned char c : {'.', ',', '!', '?', '\'', '"', '-', '_', ':', ';', '(', ')',
                            '[', ']', '/', '&', '@',  '#', '$', '%', '+', '=', '*'}) {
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
    for (unsigned char c : {'.', ',', '!', '?', '\'', '"', '-', '_', ':', ';', '(', ')',
                            '[', ']', '/', '&', '@',  '#', '$', '%', '+', '=', '*'}) {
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

/**
Safely parses a string for english words
*/
inline Self::string safeCreate(const Self::string_view &sv, char end = '\0', bool ban = true) {
    safe_create_total.fetch_add(1, std::memory_order_relaxed);
    if (sv.empty() || sv.size() > 64) { // reject long words
        safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
        return Self::string();
    }

    Self::string out;
    out.reserve(sv.size() + (end == '\0' ? 0 : 1));

    bool has_alnum = false;
    for (char c : sv) {
        unsigned char b = static_cast<unsigned char>(c);
        if (!safe_word_char_table[b]) {
            safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
            return Self::string();
        }
        if (ascii_alphanum_table[b]) {
            has_alnum = true;
        }
        out += static_cast<char>(safe_word_lowercase_table[b]);
    }
    // pure-punctuation tokens are usually noise. Allow up to 3 chars like ... maybe
    if (!has_alnum && sv.size() > 3) {
        safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
        return Self::string();
    }
    return end == '\0' ? out : out + end;
}

class SafeParser {
  public:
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

        title.reserve(parsed_object.titleWords.size());
        body.reserve(parsed_object.words.size());
        desc.reserve(parsed_object.description.size());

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
                return;
            }
            auto decision = banned_words_parser.getDecision(clean);
            switch (decision) {
            case BannedWordsParserDecision::None:
                break;
            case BannedWordsParserDecision::Restricted: // restricted words not allowed in titles
                return;
            case BannedWordsParserDecision::StopWord: // stop words allowed in titles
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
            auto decision = banned_words_parser.getDecision(clean);
            switch (decision) {
            case BannedWordsParserDecision::None:
                break;
            case BannedWordsParserDecision::Restricted:
                safeIncr(link.data.restricted_freq, 1, UINT16_MAX);
                break;
            case BannedWordsParserDecision::StopWord: // stop words not allowed in body
                continue;
            }
            body.pushBack(std::move(clean));
        }
        if (body.empty() || body.size() + title.size() < min_words) {
            return;
        }

        // parse description
        for (const auto &w : parsed_object.description) {
            auto clean = safeCreate(w);
            if (clean.empty()) {
                desc.pushBack("...");
                continue;
            }
            auto decision = banned_words_parser.getDecision(clean);
            switch (decision) {
            case BannedWordsParserDecision::None:
                break;
            case BannedWordsParserDecision::Restricted:
                safeIncr(link.data.restricted_freq, 1, UINT16_MAX);
                break;
            case BannedWordsParserDecision::StopWord:
                break;
            }
            desc.pushBack(std::move(clean));
        }

        // push links + anchors
        for (const auto &link : parsed_object.links) {
            Self::vector<Self::string> vec;
            vec.reserve(link.anchorText.size());
            bool drop = false;
            // we check each anchor text is correctly parsed
            for (const auto &anchors_sv : link.anchorText) {
                auto w = safeCreate(anchors_sv);
                if (w.empty()) {
                    drop = true;
                    break;
                }
                vec.pushBack(std::move(w));
            }
            if (drop) {
                continue;
            }
            outgoing_links.emplaceBack(LinkCodec::read(link.URL.data(), link.URL.size()));
            outgoing_links.back().anchorText = std::move(vec);
        }

        valid = true;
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
                    .desc_length = static_cast<uint8_t>(view.description.size()),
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