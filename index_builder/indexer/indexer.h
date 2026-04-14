#pragma once

#include "HashTable.h"
#include "StringLib.h"
#include "index_types.h"
#include "parsed_html_data.h"
#include "types.h"
#include <cstdint>
#include <cstring>

struct LinkRange {
    Fileoffset start;
    Fileoffset end;
};

class IndexChunkWriter {
  public:
    static constexpr uint32_t MAGIC_NUM = 0x0498EEC5;

    static inline const Self::string links_filename = "links.dat";
    static inline const Self::string anchor_filename = "anchor_dict.dat";
    static inline const Self::string dictionary_filename = "dict.dat";

    IndexChunkWriter(uint32_t expected_num_links_per_chunk,
                     uint32_t min_words = min_number_words_in_html);
    ~IndexChunkWriter();

    /**
     * REQUIRES: parsed_object is valid
     * MODIFIES: <inverted_word_index> and <index_link>
     * EFFECT: stores HTML of a link into our index
     * RETURNS: true if successfully inserted
     */
    bool insert(const ParsedHTMLDataView &parsed_object, IndexedLink &&link_info);

    /**
     * Add this anchor text if from->to is not seen before
     * Does not guarantee it appears in index, it only appears if the corresponding link is indexed
     */
    bool addAnchorText(const Self::string &to_url, const Self::string &from_url,
                       const Self::vector<Self::string_view> &text);

    /**
     * MODIFIES: disk
     * EFFECTS: writes 3 files out to folder, a links file, a regular dictionary, an anchor text
     * dictionary. Resets states for next chunk
     */
    void write(const Self::string &folder);

    static constexpr BoolTable safe_word_char_table = [] {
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

    static inline std::atomic<size_t> safe_create_total{0};
    static inline std::atomic<size_t> safe_create_rejected{0};

    static inline void logSafeCreateStats() {
        const auto total = safe_create_total.load();
        const auto rejected = safe_create_rejected.load();
        if (total == 0) {
            return;
        }
        SPDLOG_INFO("[safeCreate] rejected={}/{} ({:.2f}%)", rejected, total,
                    100.0 * rejected / total);
    }

    static void appendCodepoint(Self::string &out, uint32_t cp) {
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

    static Self::string decodeHtmlEntities(const Self::string_view &sv) {
        bool has_amp = false;
        for (size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] == '&') { has_amp = true; break; }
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
                if (sv[j] == ';') { semi = j; break; }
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
                    if (name_len < 3) { valid = false; }
                    for (size_t j = name_start + 2; valid && j < semi; ++j) {
                        char c = sv[j];
                        cp *= 16;
                        if (c >= '0' && c <= '9') cp += c - '0';
                        else if (c >= 'a' && c <= 'f') cp += c - 'a' + 10;
                        else if (c >= 'A' && c <= 'F') cp += c - 'A' + 10;
                        else valid = false;
                    }
                } else {
                    for (size_t j = name_start + 1; valid && j < semi; ++j) {
                        char c = sv[j];
                        if (c >= '0' && c <= '9') cp = cp * 10 + (c - '0');
                        else valid = false;
                    }
                }

                if (valid && cp > 0 && cp <= 0x10FFFF) {
                    appendCodepoint(result, cp);
                    i = semi + 1;
                    continue;
                }
            } else if (name_len > 0) {
                const char *name = sv.data() + name_start;
                auto eq = [&](const char *s) -> bool {
                    if (name_len != strlen(s)) return false;
                    for (size_t k = 0; k < name_len; ++k) {
                        if (name[k] != s[k]) return false;
                    }
                    return true;
                };

                bool matched = true;
                if (eq("amp")) { result.pushBack('&'); }
                else if (eq("lt")) { result.pushBack('<'); }
                else if (eq("gt")) { result.pushBack('>'); }
                else if (eq("quot") || eq("rdquo") || eq("ldquo")) { result.pushBack('"'); }
                else if (eq("apos") || eq("rsquo") || eq("lsquo")) { result.pushBack('\''); }
                else if (eq("nbsp")) { result.pushBack(' '); }
                else if (eq("ndash") || eq("mdash")) { result.pushBack('-'); }
                else if (eq("hellip")) { result += "..."; }
                else {
                    uint32_t ecp = 0;
                    if (eq("raquo")) ecp = 0xBB;
                    else if (eq("laquo")) ecp = 0xAB;
                    else if (eq("copy")) ecp = 0xA9;
                    else if (eq("reg")) ecp = 0xAE;
                    else if (eq("trade")) ecp = 0x2122;
                    else if (eq("bull")) ecp = 0x2022;
                    else if (eq("middot")) ecp = 0xB7;
                    else if (eq("times")) ecp = 0xD7;
                    else if (eq("divide")) ecp = 0xF7;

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

            result.pushBack(sv[i++]);
        }

        return result;
    }

    static Self::string safeCreate(const Self::string_view &sv, char end = '\0') {
        safe_create_total.fetch_add(1, std::memory_order_relaxed);
        if (sv.empty() || sv.size() > 64) { // reject long words
            safe_create_rejected.fetch_add(1, std::memory_order_relaxed);
            return Self::string();
        }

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
        }

        // pure-punctuation tokens are usually noise. Allow up to 3 chars like ... maybe
        if (!has_alnum && sv.size() > 3) {
            return Self::string();
        }
        if (end == '\0') {
            return Self::string(sv.data(), sv.size());
        }
        Self::string out;
        out.reserve(sv.size() + 1);
        out.append(sv.data(), sv.size());
        out += end;
        return out;
    }

    static Self::string safeJoinWithNull(const Self::vector<Self::string_view> &words) {
        Self::string key;
        for (size_t i = 0; i < words.size(); ++i) {
            if (i > 0) {
                key += '\0';
            }
            auto safe = safeCreate(words[i]);
            if (safe.empty()) {
                return Self::string();
            }
            key += words[i];
        }
        return key;
    }

  private:
    struct AccumulatedLinkData {
        static inline const uint32_t expected_anchor_phrases_per_link = 16;

        Self::HashTable<Self::string, uint32_t> anchor_phrases;
        Self::vector<Self::string> title;
        Self::vector<Self::string> description;
        StaticRankingData static_ranking;

        AccumulatedLinkData()
            : anchor_phrases([](const Self::string &a, const Self::string &b) { return a == b; },
                             [](const Self::string &key) { return strHash(key); },
                             expected_anchor_phrases_per_link),
              title(), description(), static_ranking() {}
    };
    uint32_t min_words_in_html;
    std::size_t num_tokens;
    DocEndPostingList doc_ends;

    // stores all the current links indexed in this chunk
    Self::vector<Self::string> indexed_links; // string_view will go out of scope if not careful

    // stores <all links> -> accumulated data
    Self::HashTable<Self::string, AccumulatedLinkData> accumulated_data;

    // stores the hash of the concatenated "<to>\0<from>" of any anchor text inserted -> prevent
    // duplication
    Self::HashSet<uint64_t> anchor_text_check;

    // stores <word> : vector<Post>
    Self::HashTable<Self::string, PostingList> inverted_word_index;

    static inline std::atomic<size_t> docs_total{0};
    static inline std::atomic<size_t> docs_rejected{0};

    void logDocsRejectedStats() {
        SPDLOG_INFO("[insert] docs rejected={}/{} ({:.2f}%)", docs_rejected.load(),
                    docs_total.load(),
                    100.0 * docs_rejected.load() / std::max<size_t>(1, docs_total.load()));
    }

    // just to rep end_token in a string
    static inline const Self::string end_token =
        Self::string(1, static_cast<char>(TokenType::EndOfDoc));
    static inline const Self::string title_token =
        Self::string(1, static_cast<char>(TokenType::Title));
    static inline const Self::string anchor_token =
        Self::string(1, static_cast<char>(TokenType::AnchorText));

    static inline const uint32_t average_num_unique_words_per_page = 1024;
    static inline const uint32_t average_anchors_per_link = 50;
    static inline const uint32_t average_outgoing_links_per_page = 50;
    static inline const double hashtable_load_factor = 1.5;

    static Self::vector<Self::string> splitByNull(const Self::string &key) {
        Self::vector<Self::string> words;
        Self::string current;
        for (char c : key) {
            if (c == '\0') {
                words.pushBack(current);
                current = Self::string();
            } else {
                current += c;
            }
        }
        if (!current.empty()) {
            words.pushBack(current);
        }
        return words;
    }

    template <size_t Align>
    constexpr size_t align(size_t n) {
        static_assert((Align & (Align - 1)) == 0, "alignment must be power of 2");
        return (n + Align - 1) & ~(Align - 1);
    }

    /**
     * REQUIRES: indexed_links to be a full URL
     * NOTE: writeLinks is a committing write -> MAGIC will appear at the top and is written last
     *--- LINK FILE LAYOUT ---
     * uint32_t magic
     * uint32_t num_links
     * LinkRange offsets[num_links], rep start and end of an IndexedLink, also used to find start of
     * title entries[num_links]: IndexedLink (StaticRankingData + char[link_len] + padding) ->
     * IndexedLink::write uint8_t title_word_count (0 if empty) { uint8_t word_len, char[word_len] }
     * [title_word_count] uint8_t desc_word_count (0 if empty) { uint8_t word_len, char[word_len] }
     * [desc_word_count] [padding so next entry begins on alignof(StaticRankingData)]
     */
    void writeLinks(const Self::string &folder);

    /**
     * DictionaryDiskHeader info
     * DocEndPostingList doc_ends
     * generic hash_blob inverted_word_index
     */
    void writeRegularDictionary(const Self::string &folder);

    /**
     * AnchorTextDictionaryDiskHeader info
     * DocEndPostingList doc_ends
     * generic hash_blob anchor_index
     */
    void writeAnchorDictionary(const Self::string &folder);
};