#include "parsed_html_data.h"
#include "parsers/HtmlParser.h"
#include "spdlog/spdlog.h"
#include "types.h"
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <sys/types.h>

/*
    REQUIRES: the data write must not go out of bounds of the buffer end pointer
    EFFECTS: Writes the string to the buffer and advances the provided destination pointer
    RETURNS: Number of bytes written to the buffer. Or throws exception if out of bounds write
   occured
*/
inline uint32_t writeBase(const Self::string &s, char *&out, const char *end) {
    // write the length of the word
    uint16_t len = static_cast<uint16_t>(s.size());
    if (out + sizeof(uint16_t) + len > end) {
        throw std::runtime_error("write out of bounds error in writeString");
    }
    std::memcpy(out, &len, sizeof(uint16_t)); // write the length of the word
    out += sizeof(uint16_t);
    std::memcpy(out, s.cstr(), len); // write the word itself
    out += len;
    return sizeof(uint16_t) + len;
}

/*
    REQUIRES: the data write must not go out of bounds of the buffer end pointer
    EFFECTS: Writes the string to the buffer and advances the provided destination pointer
    RETURNS: Number of bytes written to the buffer. Or throws exception if out of bounds write
   occured
*/
inline uint32_t writeString(const Self::string &s, char *&out, const char *end) {
    // write the length of the word
    uint8_t len = static_cast<uint8_t>(s.size());
    if (out + sizeof(uint8_t) + len > end) {
        throw std::runtime_error("write out of bounds error in writeString");
    }
    std::memcpy(out, &len, sizeof(uint8_t)); // write the length of the word
    out += sizeof(uint8_t);
    std::memcpy(out, s.cstr(), len); // write the word itself
    out += len;
    return sizeof(uint8_t) + len;
}

/*
    REQUIRES: the data write must not go out of bounds of the buffer end pointer. template
   represents what type we want the size to be represented as EFFECTS: Writes the size of the vector
   to the buffer and advances the provided destination pointer RETURNS: Void
*/
template <std::unsigned_integral T>
inline void writeVectorSize(const auto &vec, char *&out, const char *end) {
    T num_elts = static_cast<T>(vec.size());
    if (out + sizeof(T) > end) {
        throw std::runtime_error("write out of bounds error in writeVectorSize");
    }
    std::memcpy(out, &num_elts, sizeof(T)); // write the size of the vector
    out += sizeof(T);                       // advance pointer by size of T
    // return sizeof(T);
}

/*
    REQUIRES: the data write must not go out of bounds of the buffer end pointer
    EFFECTS: Writes the link struct to the buffer and advances the provided destination pointer
    RETURNS: Number of bytes written to the buffer. Or throws exception if out of bounds write
   occured
*/
inline uint32_t writeLink(const Link &l, char *&out, const char *end) {
    uint32_t bytesWritten = 0;
    // write url

    uint16_t enc_size = LinkCodec::encodingSize(l.URL);
    if (out + sizeof(uint16_t) + enc_size > end) {
        throw std::runtime_error("write out of bounds error in writeLink");
    }

    std::memcpy(out, &enc_size, sizeof(uint16_t)); // memcpy the size of the link
    out += sizeof(uint16_t);                       // advance pointer
    out += LinkCodec::write(l.URL, out, end);      // write out size of the link

    bytesWritten += enc_size + sizeof(uint16_t);

    writeVectorSize<uint16_t>(l.anchorText, out, end);
    bytesWritten += sizeof(uint16_t);

    // write all anchor text
    for (auto &a : l.anchorText) {
        auto w_sz = writeString(a, out, end);
        bytesWritten += w_sz;
    }
    return bytesWritten;
}

/*
    RETURNS: Size of the string plus the size of uint8_t
*/
inline uint32_t stringEncodingSize(const Self::string &s) {
    return sizeof(uint8_t) + s.size(); // the length of the word plus the actual word
}

/*
    RETURNS: Size of the string plus the size of uint8_t
*/
inline uint32_t baseEncodingSize(const Self::string &s) {
    return sizeof(uint16_t) + s.size(); // the length of the word plus the actual word
}

/*
    RETURNS: Size of the link by summing up encoded URL and the size of all anchor text
*/
inline uint32_t linkEncodingSize(const Link l) {
    uint16_t size = sizeof(uint16_t);       // this is needed to store size of link url
    size += LinkCodec::encodingSize(l.URL); // add size of the link url itself
    size += sizeof(uint16_t);               // add size of the anchorText vector length prefix
    for (const auto &a : l.anchorText) {
        size += stringEncodingSize(a);
    } // add size of all anchor text
    return size;
}

/*
    RETURNS: Size of buffer required for the entie HTMLParser Object
*/
uint32_t ParsedHTMLData::encodingSize() const {
    uint32_t total = 0;

    // DiscoveredLink
    total += sizeof(uint16_t);    // this represents the size
    total += data.encodingSize(); // this represents the actual DiscoveredLink struct

    total += sizeof(uint64_t); // this represents min_shingles_hash

    total += sizeof(uint8_t); // size of title words vector
    for (auto &title_word : parsed_html_owned.titleWords) {
        total += stringEncodingSize(title_word);
    }

    total += sizeof(uint8_t); // size of description vector
    for (auto &desc : parsed_html_owned.description) {
        total += stringEncodingSize(desc);
    }

    total += sizeof(uint16_t); // links size
    for (const auto &l : parsed_html_owned.links)
        total += linkEncodingSize(l);

    total += sizeof(uint32_t); // size of the words vector
    for (auto &word : parsed_html_owned.words) {
        total += stringEncodingSize(word);
    }

    // string base
    total += baseEncodingSize(parsed_html_owned.base);

    return total;
}

/*
    EFFECTS: Writes to disk the Parsed HTML Object
*/
uint32_t ParsedHTMLData::write(char *out, const char *end) const {
    char *start = out;

    // Write DiscoveredLink size
    uint16_t discovered_link_size = data.encodingSize();
    if (out + sizeof(uint16_t) > end) {
        throw std::runtime_error(
            "write out of bounds error in ParsedHTMLData::write (link size prefix)");
    }
    std::memcpy(out, &discovered_link_size, sizeof(uint16_t));
    out += sizeof(uint16_t);

    // Write DiscoveredLink data
    uint16_t written = data.write(out, end);
    if (written == 0) {
        throw std::runtime_error(
            "write out of bounds error in ParsedHTMLData::write (IndexedLinkData)");
    }
    assert(discovered_link_size == written);
    out += written;

    // Write uint64_t min_shingles_hash 
    if (out + sizeof(uint64_t) > end) {
        throw std::runtime_error("write out of bounds error in ParsedHTMLData::write (uint64_t)");
    }
    std::memcpy(out, &parsed_html_owned.min_shingles_hash, sizeof(uint64_t));
    out += sizeof(uint64_t);

    // num title words
    writeVectorSize<uint8_t>(parsed_html_owned.titleWords, out, end);
    for (uint8_t i = 0; i < parsed_html_owned.titleWords.size(); ++i) {
        writeString(parsed_html_owned.titleWords[i], out, end);
    }

    // num description words
    writeVectorSize<uint8_t>(parsed_html_owned.description, out, end);
    for (uint8_t i = 0; i < parsed_html_owned.description.size(); ++i) {
        writeString(parsed_html_owned.description[i], out, end);
    }

    // num links
    writeVectorSize<uint16_t>(parsed_html_owned.links, out, end);
    for (uint16_t i = 0; i < parsed_html_owned.links.size(); ++i) {
        writeLink(parsed_html_owned.links[i], out, end);
    }

    // num words
    writeVectorSize<uint32_t>(parsed_html_owned.words, out, end);
    for (uint32_t i = 0; i < parsed_html_owned.words.size(); ++i) {
        // SPDLOG_DEBUG("[ParsedHTMLData]: words - {}", parsed_html_owned.words[i].cstr());
        writeString(parsed_html_owned.words[i], out, end);
    }

    writeBase(parsed_html_owned.base, out, end);

    return static_cast<uint32_t>(out - start);
}

/*
    EFFECTS: Reads the size of the vector from the buffer and advances the provided source pointer
*/
template <typename T>
inline T readVectorSize(const char *&buf) {
    T num_elts;
    std::memcpy(&num_elts, buf, sizeof(T)); // get size of vector
    buf += sizeof(T);                       // increment the pointer
    return num_elts;                        // return size of vector
}

/*
    EFFECTS: Reads the string from the buffer and advances the provided source pointer
*/
inline Self::string_view readStringView(const char *&buf) {
    uint8_t len;
    std::memcpy(&len, buf, sizeof(uint8_t)); // get the size of the string
    buf += sizeof(uint8_t);                  // advance pointer to the start of the string
    Self::string_view s(buf, len);           // create a string view for this string
    buf += len;
    return s;
}

/*
EFFECTS : Reads the string from the buffer and advances the provided source pointer */
inline Self::string_view readBaseView(const char *&buf) {
    uint16_t len;
    std::memcpy(&len, buf, sizeof(uint16_t)); // get the size of the string
    buf += sizeof(uint16_t);                  // advance pointer to the start of the string
    Self::string_view s(buf, len);            // create a string view for this string
    buf += len;
    return s;
}

/*
    EFFECTS: Reads a Link struct from the buffer and advances the provided source pointer
*/
inline LinkView readLinkView(const char *&buf) {
    uint16_t enc_size;
    std::memcpy(&enc_size, buf, sizeof(uint16_t)); // get the size of the url
    buf += sizeof(uint16_t);                       // advance to the start of the url

    // LinkCodec::view avoids allocating a std::string instance
    Self::string_view url = LinkCodec::view(buf, enc_size); // get the view of the link url
    buf += enc_size;                                        // advance buffer

    LinkView l;
    l.URL = url;

    // read all anchor text
    uint16_t num_anchors = readVectorSize<uint16_t>(buf);
    l.anchorText.reserve(num_anchors); // set capacity for anchor text
    for (uint16_t i = 0; i < num_anchors; ++i) {
        l.anchorText.pushBack(readStringView(buf));
    }
    return l;
}

ParsedHTMLData ParsedHTMLData::read(const char *buf, const char *end) { return {}; }

/*
    REQUIRES: sufficiently sized buffer to read into
    EFFECTS: deserializes the buffer and creates a view to the parsed html object
*/
ParsedHTMLDataView ParsedHTMLDataView::read(const char *start, const char *end) {
    assert(start && end && start < end);

    // DiscoveredLinkView (prefixed by uint16_t size)
    uint16_t link_size = readVectorSize<uint16_t>(start);
    assert(start + link_size <= end);
    DiscoveredLinkView data_view(start, start + link_size);
    start += link_size;

    ParsedHTMLDataView res{data_view};

    // min shingles hash 
    res.min_shingles_hash = reinterpret_cast<uint64_t>(start);
    start += sizeof(uint64_t);

    // title words
    uint8_t num_title_words = readVectorSize<uint8_t>(start);
    res.titleWords.reserve(num_title_words);
    for (uint8_t i = 0; i < num_title_words; ++i) {
        res.titleWords.pushBack(readStringView(start));
    }

    // description words
    uint8_t num_desc_words = readVectorSize<uint8_t>(start);
    res.description.reserve(num_desc_words);
    for (uint8_t i = 0; i < num_desc_words; ++i) {
        res.description.pushBack(readStringView(start));
    }

    // links
    uint16_t num_links = readVectorSize<uint16_t>(start);
    res.links.reserve(num_links);
    for (uint16_t i = 0; i < num_links; ++i) {
        res.links.pushBack(readLinkView(start));
    }

    // words
    uint32_t num_words = readVectorSize<uint32_t>(start);
    res.words.reserve(num_words);
    for (uint32_t i = 0; i < num_words; ++i) {
        res.words.pushBack(readStringView(start));
    }

    // base //TODO: links have max size 2048: use uint16_t
    res.base = readBaseView(start);

    return res;
}
