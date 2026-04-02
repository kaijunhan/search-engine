#pragma once

#include "StringLib.h"
#include "html-parser/HtmlParser.h"
#include "types.h"
#include <cstdint>

struct LinkView {
    Self::string_view URL;
    Self::vector<Self::string_view> anchorText;
};

struct ParsedHTMLDataView {
    IndexedLinkView data; // TODO: Kai same thing here, need a DiscoveredLinkView
    Self::vector<Self::string_view> titleWords;
    Self::vector<Self::string_view> description;
    Self::vector<LinkView> links;
    Self::vector<Self::string_view> words;
    Self::string_view base;

    static ParsedHTMLDataView read(const char *start, const char *end);
};

struct ParsedHTMLData {
    IndexedLink data;             // TODO: Kai, this might be a DiscoveredLink instead
    HtmlParser parsed_html_owned; // this is initialized in the constructor and used when writing

    ParsedHTMLDataView parsed_html_view;
    /**
    Writes out to disk in the following way
    --- DiskLayout ---
    [uint16_t size] <- link.encodingSize() this is the size of the IndexedLink
    IndexedLink link // uses its own serialization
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

/*
    Self::vector<Self::string> titleWords;

    Self::vector<Self::string> description;

    Self::vector<Link> links;

    Self::vector<Self::string> words;

    Self::string base;
*/