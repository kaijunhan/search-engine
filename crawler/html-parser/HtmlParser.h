#pragma once

#include "Common.h"
#include "HashTable.h"
#include "HtmlTags.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "spdlog/spdlog.h"
#include "types.h"
#include <cstdint>

class Link {
  public:
    Self::string URL;
    Self::vector<Self::string> anchorText;

    Link(Self::string &&URL) : URL(std::move(URL)) {}
};

// NOTE: this provides the fastest possible lookup time
// other options include std::array, or manually defining all 256 entries
// in release builds std::array and this are probably the same, but here
// we explicitly incur near 0 overhead for [] accesses
struct BoolTable {
    bool data[256];
    constexpr BoolTable() : data{} {}
    __attribute__((always_inline)) constexpr bool operator[](unsigned char c) const {
        return data[c];
    }
};

static constexpr auto make_table = [](std::initializer_list<unsigned char> chars) {
    BoolTable t{};
    for (auto c : chars)
        t.data[c] = true;
    return t;
};

static constexpr BoolTable ws_table = make_table({'\t', '\n', '\v', '\f', '\r', ' '});
static constexpr BoolTable ws_or_tag_table = make_table({'\t', '\n', '\v', '\f', '\r', ' ', '<'});

class HtmlParser {
  public:
    bool valid;
    uint32_t num_unique_words;
    size_t original_html_size;
    Self::vector<Self::string> words, titleWords;
    Self::vector<Link> links;
    Self::vector<Self::string> description; // TODO: parse this
    Self::string base;
    bool valid_base;

    HtmlParser() : valid(false) {}

    // NOTE: we only parse if:
    // - its a valid title (ASCII only words)
    // - title length is < UINT8_MAX
    // - all words < UINT8_MAX
    HtmlParser(const char *buffer, size_t length)
        : valid(false), original_html_size(length), valid_base(false) {
        words.reserve(length / 8);
        titleWords.reserve(32);
        // NOTE: we must init all the vectors before we can call parse
        valid = parse(buffer, length) && (words.size() > 0 || titleWords.size() > 0);
        // TODO: is there a better way to count unique words? Store only as a hashset as opposed to
        // words/titleWords?
        // NOTE: we need this before inserting into the index so we know where to insert previously,
        // we computed unique words using indexer structures, but now for speed we want it here so
        // inserting into each tier is multithreaded
        Self::HashTable<Self::string, bool> unique_set(
            [](const Self::string &a, const Self::string &b) { return a == b; },
            [](const Self::string &key) { return strHash(key); }, words.size() + titleWords.size());
        const auto countUniqueWords = [&](const Self::vector<Self::string> &vec) {
            for (const auto &word : vec) {
                if (unique_set.Find(word) == nullptr) {
                    ++num_unique_words;
                    unique_set[word] = true;
                }
            }
        };
        countUniqueWords(words);
        countUniqueWords(titleWords);
    }

  private:
    bool isValidUrl(const char *start, const char *end) {
        static constexpr char https[] = "https://";
        static constexpr size_t https_len = 8;
        if (end - start < 14) // too short for https://xxx.xx
            return false;
        return memcmp(start, https, https_len) == 0;
    }

    bool parse(const char *buffer, size_t length) {
        if (length == 0) {
            return false;
        }

        bool in_link = false;
        bool in_title = false;
        bool in_tag = false;
        bool url_detected = false;
        bool discard_section = false;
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

        auto handlePreviousWord = [&](const char *start, const char *end) {
            auto &curr_vec = in_title ? titleWords : words;
            if (prev_word_token == start - 1 && !curr_vec.empty()) {
                curr_vec.back().append(start, end - start);
                if (in_link && url_detected)
                    links.back().anchorText.back().append(start, end - start);
            } else {
                curr_vec.emplaceBack(start, end - start);
                if (in_link && url_detected)
                    links.back().anchorText.emplaceBack(start, end - start);
            }
            prev_word_token = end - 1;
        };

#define returnPtrIfEnd(c)                                                                          \
    if (c >= end) [[unlikely]]                                                                     \
        return true;

#define checkWordLen(start, end)                                                                   \
    {                                                                                              \
        if (end - start >= UINT8_MAX) [[unlikely]] {                                               \
            return false;                                                                          \
        }                                                                                          \
    }

        for (;;) {
            prev_char = *p++;
            returnPtrIfEnd(p);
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
                        while (++p < end)
                            if (*p == '>' && *(p - 1) == '-' && *(p - 2) == '-')
                                break;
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
                    case DesiredAction::Discard:
                        break;
                    case DesiredAction::DiscardSection:
                        discard_section = true;
                        break;
                    case DesiredAction::OrdinaryText:
                        in_tag = false;
                        --start;
                        advToWordEnd(p);
                        checkWordLen(start, p);
                        handlePreviousWord(start, p);
                        break;
                    }
                } else { // closing tag
                    const char *start = ++p;
                    advToTokenEnd(p);
                    returnPtrIfEnd(p);
                    curr_action = LookupPossibleTag(start, p);
                    if (discard_section) {
                        if (curr_action == DesiredAction::DiscardSection)
                            discard_section = false;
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
                        handlePreviousWord(start, p);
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
                            valid_base = true;
                            if (base[base.size() - 1] != '/') {
                                base.pushBack('/');
                            }
                        }
                    } else {
                        if (isValidUrl(url_start, url_end)) {
                            url_detected = true;
                            links.emplaceBack(Self::string(url_start, url_end - url_start));
                        } else if (valid_base && !base.empty()) {
                            url_detected = true;
                            if (*url_start == '/') {
                                ++url_start;
                            }
                            SPDLOG_INFO(
                                "Relative link: [{}]",
                                (base + Self::string(url_start, url_end - url_start)).cstr());
                            links.emplaceBack(base + Self::string(url_start, url_end - url_start));
                        }
                    }
                } else {
                    advToTokenEnd(p);
                }
            } else {
                if (in_title) {
                    if (!advToWordEndValid(p) || p - token_start >= UINT8_MAX) [[unlikely]] {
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
                if (in_link && url_detected)
                    links.back().anchorText.emplaceBack(token_start, p - token_start);
                prev_word_token = p - 1;
            }
        }
        return true;
    }
};