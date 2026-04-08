#pragma once

#include "StringLib.h"
#include "parsers/HtmlParser.h"
#include "types.h"
#include <cstdint>
#include <sstream>

struct LinkView {
    Self::string_view URL;
    Self::vector<Self::string_view> anchorText;
};

struct ParsedHTMLDataView {
    DiscoveredLinkView data; // TODO: need a DiscoveredLinkView
    Self::vector<Self::string_view> titleWords;
    Self::vector<Self::string_view> description;
    Self::vector<LinkView> links;
    Self::vector<Self::string_view> words;
    Self::string_view base;
    uint64_t min_shingles_hash = 0;

    static ParsedHTMLDataView read(const char *start, const char *end);

    friend std::ostream &operator<<(std::ostream &os, const ParsedHTMLDataView &v) {
        os << "ParsedHTMLDataView {\n  data: " << v.data << "\n";
        os << "  titleWords: [";
        for (size_t i = 0; i < v.titleWords.size(); ++i) {
            if (i)
                os << ", ";
            os << '"' << v.titleWords[i] << '"';
        }
        os << "]\n  description: [";
        for (size_t i = 0; i < v.description.size(); ++i) {
            if (i)
                os << ", ";
            os << '"' << v.description[i] << '"';
        }
        os << "]\n  links: [\n";
        for (const auto &link : v.links) {
            os << "    { URL: '" << link.URL << "', anchorText: [";
            for (size_t j = 0; j < link.anchorText.size(); ++j) {
                if (j)
                    os << ", ";
                os << '"' << link.anchorText[j] << '"';
            }
            os << "] }\n";
        }
        os << "  ]\n  words: [";
        for (size_t i = 0; i < v.words.size(); ++i) {
            if (i)
                os << ", ";
            os << '"' << v.words[i] << '"';
        }
        os << "]\n  base: '" << v.base << "'\n}";
        return os;
    }
};

struct ParsedHTMLData {
    DiscoveredLink data;
    HtmlParser parsed_html_owned; // this is initialized in the constructor and used when writing

    /**
    Writes out to disk in the following way
    --- DiskLayout ---
    [uint16_t size] <- link.encodingSize() this is the size of the IndexedLink
    IndexedLink link // uses its own serialization
    [uint64_t size] min_shingles_hash
    [uint8_t num_title_words]
        [uint8_t word_len][char[word_len]]
        ... x num_title_words times
    [uint8_t num_desc_words]
        [uint8_t word_len][char[word_len]]
        ... x num_desc_words times
    [uint16_t num_links] <- these are outgoing links
        [link - LinkCodec encoded URL but normal anchortext]
        ... x num_links times
        [uint16_t url size] [LinkCodec encoded URL] [uint16_t anchortext vector size] ... x
    num_anchor_text times [uint32_t num_words] [uint8_t word_len][char[word_len]]
        ... x num_words times
    */

    static ParsedHTMLData read(const char *buf, const char *end);
    uint32_t write(char *buf, const char *end) const;
    uint32_t encodingSize() const;
};
