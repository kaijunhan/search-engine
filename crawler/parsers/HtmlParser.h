#pragma once

#include "../config.h"
#include "Common.h"
#include "HtmlTags.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "parser_types.h"
#include "spdlog/spdlog.h"
#include "types.h"
#include <cstdint>
#include <limits>

class HtmlParser {

  public:
    bool valid;
    bool valid_base;
    uint32_t num_header_tags;
    uint64_t min_shingles_hash;
    uint32_t original_html_size;
    Self::vector<Self::string> words, titleWords;
    Self::vector<Link> links;
    Self::vector<Self::string> description;
    Self::string base;

    static constexpr auto num_random_samples = 200;
    static constexpr auto shingle_size = 7;

    HtmlParser()
        : valid(false), valid_base(false), num_header_tags(0), min_shingles_hash(0),
          original_html_size(0) {}

    // NOTE: we only parse if:
    // - its a valid title (ASCII only words)
    // - title length is < UINT8_MAX
    // - all words < UINT8_MAX
    // ALSO: links > MAX_URL_LENGTH_ALLOWED are not considered
    HtmlParser(const Self::string &buffer, size_t min_words_for_valid = min_number_words_in_html)
        : valid(false), valid_base(false), num_header_tags(0),
          min_shingles_hash(std::numeric_limits<size_t>::max()), original_html_size(buffer.size()) {
        if (buffer.size() > std::numeric_limits<uint32_t>::max()) [[unlikely]] {
            return;
        }
        words.reserve(buffer.size() / 16);
        titleWords.reserve(32);
        // NOTE: we must init all the vectors before we can call parse
        valid = parse(buffer.data(), buffer.size()) &&
                (words.size() > 0 || titleWords.size() > 0) &&
                (titleWords.size() + words.size() >= min_words_for_valid);
        if (!valid) {
            min_shingles_hash = 0;
        }
    }

  private:
    bool parse(const char *buffer, size_t length) {
        if (length == 0) {
            return false;
        }
        // compute every % shingle_compute_points
        int shingle_compute_points = length / num_random_samples;
        if (shingle_compute_points == 0) { // page is too short to be worth
            return false;
        }

        bool in_link = false;
        bool in_title = false;
        bool in_tag = false;
        bool url_detected = false;
        bool discard_section = false;
        Self::string_view discard_string;
        DesiredAction curr_action;
        const char *end = buffer + length;
        const char *prev_word_token = buffer;
        char prev_char;
        const char *p = buffer;

        auto advToTokenEnd = [&](const char *&c) {
            while (c < end && !(in_tag && *c == '>') &&
                   !ws_or_tag_table[static_cast<unsigned char>(*c)])
                ++c;
        };
        auto advToWordEnd = [&](const char *&c) {
            while (c < end && !ws_or_tag_table[static_cast<unsigned char>(*c)])
                ++c;
        };
        auto advToWordEndValid = [&](const char *&c) {
            while (c < end && !ws_or_tag_table[static_cast<unsigned char>(*c)]) {
                if (static_cast<int>(*c) >= 128) {
                    // https://www.asciitable.com/
                    // we only support regular ASCII
                    return false;
                }
                ++c;
            }
            return true;
        };
        auto toLowerChar = [](char c) {
            if (c >= 'A' && c <= 'Z') {
                return static_cast<char>(c - 'A' + 'a');
            }
            return c;
        };
        auto caseInsensitiveEquals = [&](const char *lhs, size_t lhs_len, const char *rhs) {
            size_t rhs_len = 0;
            while (rhs[rhs_len] != '\0') {
                ++rhs_len;
            }
            if (lhs_len != rhs_len) {
                return false;
            }
            for (size_t i = 0; i < lhs_len; ++i) {
                if (toLowerChar(lhs[i]) != rhs[i]) {
                    return false;
                }
            }
            return true;
        };
        auto parseMetaDescription = [&](const char *attr_start) {
            const char *tag_end = attr_start;
            while (tag_end < end && *tag_end != '>') {
                ++tag_end;
            }

            bool is_description_meta = false;
            const char *content_start = nullptr;
            const char *content_end = nullptr;

            const char *c = attr_start;
            while (c < tag_end) {
                while (c < tag_end && ws_table[static_cast<unsigned char>(*c)]) {
                    ++c;
                }
                if (c >= tag_end || *c == '/' || *c == '>') {
                    ++c;
                    continue;
                }

                const char *key_start = c;
                while (c < tag_end && !ws_table[static_cast<unsigned char>(*c)] && *c != '=' &&
                       *c != '>') {
                    ++c;
                }
                const char *key_end = c;

                while (c < tag_end && ws_table[static_cast<unsigned char>(*c)]) {
                    ++c;
                }
                if (c >= tag_end || *c != '=') {
                    continue;
                }
                ++c;

                while (c < tag_end && ws_table[static_cast<unsigned char>(*c)]) {
                    ++c;
                }
                if (c >= tag_end) {
                    break;
                }

                char quote = '\0';
                if (*c == '"' || *c == '\'') {
                    quote = *c;
                    ++c;
                }

                const char *value_start = c;
                if (quote != '\0') {
                    while (c < tag_end && *c != quote) {
                        ++c;
                    }
                } else {
                    while (c < tag_end && !ws_table[static_cast<unsigned char>(*c)] && *c != '>') {
                        ++c;
                    }
                }
                const char *value_end = c;

                if (quote != '\0' && c < tag_end && *c == quote) {
                    ++c;
                }

                const auto key_len = static_cast<size_t>(key_end - key_start);
                const auto value_len = static_cast<size_t>(value_end - value_start);

                if (caseInsensitiveEquals(key_start, key_len, "name") ||
                    caseInsensitiveEquals(key_start, key_len, "property")) {
                    if (caseInsensitiveEquals(value_start, value_len, "description") ||
                        caseInsensitiveEquals(value_start, value_len, "og:description") ||
                        caseInsensitiveEquals(value_start, value_len, "twitter:description")) {
                        is_description_meta = true;
                    }
                } else if (caseInsensitiveEquals(key_start, key_len, "content")) {
                    content_start = value_start;
                    content_end = value_end;
                }
            }

            if (is_description_meta && content_start != nullptr && content_end != nullptr &&
                content_start < content_end) {
                const char *c = content_start;
                while (c < content_end && description.size() < UINT8_MAX) {
                    while (c < content_end && ws_table[static_cast<unsigned char>(*c)]) {
                        ++c;
                    }
                    if (c >= content_end) {
                        break;
                    }

                    const char *word_start = c;
                    while (c < content_end && !ws_table[static_cast<unsigned char>(*c)]) {
                        if (static_cast<unsigned char>(*c) >= 128) {
                            break;
                        }
                        ++c;
                    }

                    const auto word_len = static_cast<size_t>(c - word_start);
                    if (word_len > 0 && word_len < UINT8_MAX) {
                        description.emplaceBack(word_start, word_len);
                    }

                    while (c < content_end && !ws_table[static_cast<unsigned char>(*c)]) {
                        ++c;
                    }
                }
            }
        };
        auto handlePreviousWord = [&](const char *start, const char *end) {
            auto &curr_vec = in_title ? titleWords : words;
            if (prev_word_token == start - 1 && !curr_vec.empty()) {
                curr_vec.back().append(start, end - start);
                if (curr_vec.back().size() > UINT8_MAX) {
                    return false;
                }
                if (in_link && url_detected) {
                    links.back().anchorText.back().append(start, end - start);
                    if (links.back().anchorText.back().size() > UINT8_MAX) {
                        return false;
                    }
                }
            } else {
                curr_vec.emplaceBack(start, end - start);
                if (in_link && url_detected)
                    links.back().anchorText.emplaceBack(start, end - start);
            }
            prev_word_token = end - 1;
            return true;
        };

#define returnPtrIfEnd(c)                                                                          \
    if (c >= end) [[unlikely]]                                                                     \
        return true;

#define checkWordLen(start, end)                                                                   \
    {                                                                                              \
        if (end - start > UINT8_MAX) [[unlikely]] {                                                \
            return false;                                                                          \
        }                                                                                          \
    }

        for (;;) {
            prev_char = *p++;
            returnPtrIfEnd(p);
            if ((end - p) % shingle_compute_points == 0) {
                if (words.size() > shingle_size) {
                    auto start =
                        rand() % (words.size() - shingle_size); // we don't consider the last word
                                                                // since it may still be added to
                    uint64_t shingle_hash = 0;
                    for (auto i = start; i < start + shingle_size; ++i) {
                        hash_combine(shingle_hash, strHash(words[i]));
                    }
                    min_shingles_hash = std::min(min_shingles_hash, shingle_hash);
                }
            }
            if (prev_char == '>' && in_tag) {
                in_tag = false;
                if (*(p - 2) == '/' &&
                    (curr_action == DesiredAction::Embed || curr_action == DesiredAction::Base))
                    in_link = false;
            }
            if (ws_table[static_cast<unsigned char>(*p)] || *p == '<')
                continue;
            if (prev_char == '<') {
                in_tag = true;
                if (*p != '/') { // opening tag
                    if (discard_section) {
                        continue;
                    }
                    const char *start = p;
                    if (start + 2 < end && *start == '!' && *(start + 1) == '-' &&
                        *(start + 2) == '-') {
                        p += 3;
                    } else {
                        advToTokenEnd(p);
                        returnPtrIfEnd(p);
                        if (*p == '>' && *(p - 1) == '/')
                            --p;
                    }
                    curr_action = LookupPossibleTag(start, p);
                    switch (curr_action) {
                    case DesiredAction::Comment:
                        while (++p < end) {
                            if (*p == '>' && *(p - 1) == '-' && *(p - 2) == '-') {
                                break;
                            }
                        }
                        in_tag = false;
                        break;
                    case DesiredAction::Anchor:
                    case DesiredAction::Base:
                    case DesiredAction::Embed:
                        in_link = true;
                        break;
                    case DesiredAction::Title:
                        in_title = true;
                        break;
                    case DesiredAction::Header:
                        num_header_tags++;
                        [[fallthrough]]; // discard rest of header token
                    case DesiredAction::Discard:
                        if (description.empty() &&
                            caseInsensitiveEquals(start, static_cast<size_t>(p - start), "meta")) {
                            parseMetaDescription(p);
                        }
                        while (p < end && *p != '>') {
                            ++p;
                        }
                        break;
                    case DesiredAction::DiscardSection:
                        discard_section = true;
                        discard_string = Self::string_view{start, static_cast<size_t>(p - start)};
                        break;
                    case DesiredAction::OrdinaryText:
                        in_tag = false;
                        --start;
                        advToWordEnd(p);
                        checkWordLen(start, p);
                        if (!handlePreviousWord(start, p)) {
                            return false;
                        }
                        break;
                    }
                } else { // closing tag
                    const char *start = ++p;
                    advToTokenEnd(p);
                    returnPtrIfEnd(p);
                    curr_action = LookupPossibleTag(start, p);
                    if (discard_section) {
                        if (curr_action == DesiredAction::DiscardSection &&
                            discard_string ==
                                Self::string_view(start, static_cast<size_t>(p - start))) {
                            discard_section = false;
                        }
                        continue;
                    }
                    switch (curr_action) {
                    case DesiredAction::Anchor:
                    case DesiredAction::Base:
                    case DesiredAction::Embed:
                        in_link = false;
                        url_detected = false;
                        break;
                    case DesiredAction::Title:
                        in_title = false;
                        break;
                    case DesiredAction::OrdinaryText:
                        in_tag = false;
                        start -= 2;
                        advToWordEnd(p);
                        checkWordLen(start, p);
                        if (!handlePreviousWord(start, p)) {
                            return false;
                        }
                        break;
                    default:
                        break;
                    }
                }
                continue;
            }

            if (discard_section) {
                continue;
            }

            const char *token_start = p;
            if (in_tag) {
                if (in_link) {
                    const char *curr_comp;
                    uint32_t prefix_len;
                    switch (curr_action) {
                    case DesiredAction::Base:
                        if (!base.empty())
                            continue;
                        [[fallthrough]];
                    case DesiredAction::Anchor:
                        curr_comp = "href=\"";
                        prefix_len = 6;
                        break;
                    case DesiredAction::Embed:
                        curr_comp = "src=\"";
                        prefix_len = 5;
                        break;
                    default:
                        advToTokenEnd(p);
                        continue;
                    }
                    if (end - p <= prefix_len || memcmp(p, curr_comp, prefix_len) != 0) {
                        advToTokenEnd(p);
                        continue;
                    }
                    const char *url_start = p + prefix_len;
                    const char *url_end = url_start;
                    while (url_end < end && *url_end != '"')
                        ++url_end;
                    if (url_start >= url_end) {
                        continue;
                    }
                    p = url_end + 1;

                    if (curr_action == DesiredAction::Base) {
                        base = Self::string(url_start, url_end - url_start);
                        ParsedUrl b(base);
                        if (b.valid) {
                            assert(base.startsWith("https://"));
                            valid_base = true;
                            if (base[base.size() - 1] != '/') {
                                base.pushBack('/');
                            }
                        }
                    } else {
                        if (hasService(url_start, url_end)) {
                            if ((url_end - url_start) <= MAX_URL_LENGTH_ALLOWED &&
                                isPredictedHttps(url_start, url_end)) {
                                url_detected = true;
                                links.emplaceBack(Self::string(url_start, url_end - url_start));
                            }
                        } else if (valid_base && !base.empty()) {
                            if (*url_start == '/') {
                                ++url_start;
                            }
                            Self::string full = base + Self::string(url_start, url_end - url_start);
                            if (full.size() > MAX_URL_LENGTH_ALLOWED) {
                                continue;
                            }
                            url_detected = true;
                            SPDLOG_DEBUG("Relative link: [{}]", full.cstr());
                            links.emplaceBack(std::move(full));
                        }
                    }
                } else {
                    advToTokenEnd(p);
                }
            } else {
                if (in_title) {
                    if (!advToWordEndValid(p) || p - token_start > UINT8_MAX) [[unlikely]] {
                        return false;
                    }

                    titleWords.emplaceBack(token_start, p - token_start);
                    if (titleWords.size() >= UINT8_MAX) [[unlikely]] {
                        return false;
                    }
                } else {
                    advToWordEnd(p);
                    checkWordLen(token_start, p);
                    words.emplaceBack(token_start, p - token_start);
                }
                if (in_link && url_detected) {
                    checkWordLen(token_start, p);
                    links.back().anchorText.emplaceBack(token_start, p - token_start);
                }
                prev_word_token = p - 1;
            }
        }
        return true;
    }

  private:
    friend std::ostream &operator<<(std::ostream &os, const HtmlParser &p) {
        os << "HtmlParser {\n";
        os << "  valid: " << p.valid << "\n";
        os << "  original_html_size: " << p.original_html_size << "\n";
        os << "  words: [";
        for (size_t i = 0; i < p.words.size(); ++i) {
            if (i)
                os << ", ";
            os << '"' << p.words[i] << '"';
        }
        os << "]\n  titleWords: [";
        for (size_t i = 0; i < p.titleWords.size(); ++i) {
            if (i)
                os << ", ";
            os << '"' << p.titleWords[i] << '"';
        }
        os << "]\n  links: [\n";
        for (const auto &link : p.links) {
            os << "    { URL: '" << link.URL << "', anchorText: [";
            for (size_t j = 0; j < link.anchorText.size(); ++j) {
                if (j)
                    os << ", ";
                os << '"' << link.anchorText[j] << '"';
            }
            os << "] }\n";
        }
        os << "  ]\n  description: [\n";
        for (size_t i = 0; i < p.description.size(); ++i) {
            os << "    [" << i << "] \"" << p.description[i] << "\",\n";
        }
        os << "  ]\n  base: '" << p.base << "'\n";
        os << "  valid_base: " << p.valid_base << "\n";
        os << "  min_shingles_hash: " << p.min_shingles_hash << "\n";
        os << "}";
        return os;
    }
};