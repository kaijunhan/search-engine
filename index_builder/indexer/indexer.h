#pragma once

#include "Common.h"
#include "HashTable.h"
#include "StringLib.h"
#include "index_types.h"
#include "parsed_html_data.h"
#include "safe_parser.h"
#include "types.h"
#include "weights.h"
#include <cstdint>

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
    bool insert(SafeParser &&parsed_obj);

    /**
     * Add this anchor text if from->to is not seen before
     * Does not guarantee it appears in index, it only appears if the corresponding link is indexed
     */
    bool addAnchorText(const Self::string &to_url, const Self::string &from_url,
                       const Self::vector<Self::string> &text);

    /**
     * MODIFIES: disk
     * EFFECTS: writes 3 files out to folder, a links file, a regular dictionary, an anchor text
     * dictionary. Resets states for next chunk
     */
    void write(const Self::string &folder);

    static Self::string safeJoinWithNull(const Self::vector<Self::string> &words) {
        Self::string key;
        for (size_t i = 0; i < words.size(); ++i) {
            if (i > 0) {
                key += '\0';
            }
            auto safe = safeCreate(words[i]);
            if (safe.empty()) {
                return Self::string();
            }
            key += safe;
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