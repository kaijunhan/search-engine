#pragma once

#include "StringLib.h"
#include "link_data.h"
#include "parsers/HtmlParser.h"
#include <cstdint>

struct LinkView {
    Self::string_view URL;
    Self::vector<Self::string_view> anchorText;
};

struct ParsedHTMLDataView {
    StoredLinkView data; // TODO: need a DiscoveredLinkView
    Self::vector<Self::string_view> titleWords;
    Self::vector<Self::string_view> description;
    Self::vector<LinkView> links;
    Self::vector<Self::string_view> words;
    Self::string_view base;
    uint32_t num_header_tags;
    uint32_t gzip_size;
    uint32_t html_len;
    uint64_t min_shingles_hash = 0;

    static ParsedHTMLDataView read(const char *start, const char *end);

    friend std::ostream &operator<<(std::ostream &os, const ParsedHTMLDataView &v) {
        os << "ParsedHTMLDataView {\n";
        os << "  data: " << v.data << "\n";
        os << "  titleWords: [\n";
        for (const auto &word : v.titleWords) {
            os << "    \"" << word << "\",\n";
        }
        os << "  ]\n";
        os << "  description: [\n";
        for (const auto &desc : v.description) {
            os << "    \"" << desc << "\",\n";
        }
        os << "  ]\n";
        os << "  links: [\n";
        for (const auto &link : v.links) {
            os << "    { URL: '" << link.URL << "', anchorText: [\n";
            for (const auto &a : link.anchorText) {
                os << "      \"" << a << "\",\n";
            }
            os << "    ] },\n";
        }
        os << "  ]\n";
        os << "  words: [\n";
        for (const auto &w : v.words) {
            os << "    \"" << w << "\",\n";
        }
        os << "  ]\n";
        os << "  base: '" << v.base << "'\n";
        os << "  num_header_tags: " << v.num_header_tags << "\n";
        os << "  gzip_size: " << v.gzip_size << "\n";
        os << "  html_len: " << v.html_len << "\n";
        os << "  min_shingles_hash: " << v.min_shingles_hash << "\n";
        os << "}";
        return os;
    }
};

struct ParsedHTMLData {
    StoredLink data;
    HtmlParser parsed_html_owned; // this is initialized in the constructor and used when writing
    uint32_t gzip_size;           // note: 0 for error

    /**
    Writes out to disk in the following way
    --- DiskLayout ---
    [uint8_t size] <- link.encodingSize() this is the size of the StoredLink
    StoredLink link // uses its own serialization
    [uint32_t num_header_tags]
    [uint32_t gzip_size]
    [uint64_t min_shingles_hash]
    [uint8_t num_title_words]
        [uint8_t word_len][char[word_len]]
        ... x num_title_words times
    [uint8_t num_desc_words]
        [uint8_t word_len][char[word_len]]
        ... x num_desc_words times
    [uint16_t num_links] <- these are outgoing links
        [link - LinkCodec encoded URL but normal anchortext]
        ... x num_links times
        [uint8_t url size] [LinkCodec encoded URL] [uint16_t anchortext vector size] ... x
    num_anchor_text times [uint32_t num_words] [uint8_t word_len][char[word_len]]
        ... x num_words times
    */

    static ParsedHTMLData read(const char *buf, const char *end);
    uint32_t write(char *buf, const char *end) const;
    uint32_t encodingSize() const;
};
