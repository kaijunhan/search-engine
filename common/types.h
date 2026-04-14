/**
Stores common types used everywhere in search engine
*/
#pragma once

#include "hashing_structures/Common.h"
#include "hashing_structures/hashset.h"
#include "smart_ptr/smart_ptr.h"
#include "string_lib/StringLib.h"
#include "utf_encoding/utf8.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>

// with ~2000 words per page, a 100k index chunk will be 200M words, well within 4B
// uint32_t should suffice for WordPosition
using WordPosition = uint32_t;
using Fileoffset = uint32_t; // index chunk size targetting to be 100-500MB << 4GB, so this is ok
using DocumentNumber = uint32_t;

constexpr auto L1CacheSize = std::hardware_destructive_interference_size;
constexpr uint16_t HTTPS_LEN = 8; // https:// (8)
constexpr uint16_t HTTP_LEN = 7;  // http:// (7)

constexpr auto MAX_DIST_ALLOWED = 10;
// NOTE: we depend on URL being less than UINT8_MAX - sizeof(StaticRankingData) elsewhere
// -10 for buffer space in case of off by 1 errors anywhere -> ideally should never happen
// but we have a lot of restrictions on link_size so its very possible something was missed
constexpr auto MAX_URL_LENGTH_ALLOWED = std::numeric_limits<uint8_t>::max() - 28 -
                                        10; // NOTE: SRD size has changed, but -10 buffer is enough
// Note: We should probably only index links that aren't nested too deep in the web server's
// directory
constexpr auto MAX_NESTING_ALLOWED = 10;
constexpr float IDEAL_NUM_INCOMING_LINKS = 400;
constexpr float IDEAL_LINK_DENSITY = 100;
constexpr uint16_t IDEAL_TITLE_LENGTH = 50;
constexpr float MAX_TWO_SHINGLE_SCORE = 10;
constexpr float MAX_THREE_SHINGLE_SCORE = 10;
constexpr uint16_t MAX_NUM_HEADER_TAGS = 150;
const uint8_t IDEAL_DESC_LENGTH = 120;

enum class LinkTierList : int { S_tier = 0, A_tier, B_tier, C_tier, D_tier, Valid_Count, Discard };

enum class TokenType : char {
    Url = '#',
    Title = '@',
    AnchorText = '$',
    EndOfDoc = '%',
};

using PercentEncodingSet = Self::HashSet<Self::string_view>;

inline const PercentEncodingSet &getPercentEncodingSet() {
    static PercentEncodingSet table = []() {
        PercentEncodingSet t(
            [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
            [](const Self::string_view &key) { return strHash(key); }, 128);

        t.insert("3A"); // ':'
        t.insert("2F"); // '/'
        t.insert("3F"); // '?'
        t.insert("23"); // '#'
        t.insert("5B"); // '['
        t.insert("5D"); // ']'
        t.insert("40"); // '@'
        t.insert("24"); // '!'
        t.insert("21"); // '$'
        t.insert("26"); // '&'
        t.insert("27"); // "'"
        t.insert("28"); // '('
        t.insert("29"); // ')'
        t.insert("2A"); // '*'
        t.insert("2B"); // '+'
        t.insert("2C"); // ','
        t.insert("3B"); // ';'
        t.insert("3D"); // '='
        t.insert("25"); // '%'
        t.insert("20"); // ' '

        t.Optimize();
        return t;
    }();
    return table;
}

static const PercentEncodingSet percent_encoding_set = getPercentEncodingSet();

using DomainTierTable = Self::HashTable<Self::string_view, LinkTierList>;
inline const DomainTierTable &getDomainTierTable() {
    static DomainTierTable table = []() {
        DomainTierTable t(
            [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
            [](const Self::string_view &key) { return strHash(key); }, 128);

        t[".gov"] = LinkTierList::S_tier;
        t[".edu"] = LinkTierList::S_tier;
        t[".int"] = LinkTierList::S_tier;
        t[".mil"] = LinkTierList::S_tier;
        t[".ac.uk"] = LinkTierList::S_tier;
        t[".ac.au"] = LinkTierList::S_tier;

        t[".com"] = LinkTierList::A_tier;
        t[".org"] = LinkTierList::A_tier;
        t[".net"] = LinkTierList::A_tier;
        t[".uk"] = LinkTierList::A_tier;
        t[".ca"] = LinkTierList::A_tier;
        t[".au"] = LinkTierList::A_tier;
        t[".us"] = LinkTierList::A_tier;
        t[".nz"] = LinkTierList::A_tier;
        t[".ie"] = LinkTierList::A_tier;
        t[".co.uk"] = LinkTierList::A_tier;
        t[".com.au"] = LinkTierList::A_tier;
        t[".co.nz"] = LinkTierList::A_tier;

        t[".io"] = LinkTierList::B_tier;
        t[".co"] = LinkTierList::B_tier;
        t[".dev"] = LinkTierList::B_tier;
        t[".app"] = LinkTierList::B_tier;
        t[".ai"] = LinkTierList::B_tier;

        t[".info"] = LinkTierList::C_tier;
        t[".biz"] = LinkTierList::C_tier;
        t[".online"] = LinkTierList::C_tier;
        t[".site"] = LinkTierList::C_tier;
        t[".tech"] = LinkTierList::C_tier;
        t[".store"] = LinkTierList::C_tier;
        t[".xyz"] = LinkTierList::C_tier;
        t[".top"] = LinkTierList::C_tier;
        t[".click"] = LinkTierList::C_tier;
        t[".link"] = LinkTierList::C_tier;

        t.Optimize();
        return t;
    }();
    return table;
}
static const DomainTierTable domain_tier_table = getDomainTierTable();

inline const LinkTierList get_domain_tierlist(const Self::string_view host) {
    auto pos = host.rfind('.');
    if (pos == Self::string_view::npos) {
        return LinkTierList::D_tier;
    }
    auto it = domain_tier_table.Find(host.data() + pos);
    if (it != nullptr) {
        return it->value;
    }
    // unknown TLDs are still crawled, but with lowest priority.
    return LinkTierList::D_tier;
}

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

constexpr auto make_table = [](std::initializer_list<unsigned char> chars) {
    BoolTable t{};
    for (auto c : chars)
        t.data[c] = true;
    return t;
};

struct Uint8Table {
    uint8_t data[256];
    constexpr Uint8Table() : data{} {}
    __attribute__((always_inline)) constexpr uint8_t operator[](unsigned char c) const {
        return data[c];
    }
};

// Fast lookup table for ASCII alphanumeric characters (0-9, A-Z, a-z)
constexpr BoolTable ascii_alphanum_table = [] {
    BoolTable t{};
    for (unsigned char c = 48; c <= 57; ++c)
        t.data[c] = true; // 0-9
    for (unsigned char c = 65; c <= 90; ++c)
        t.data[c] = true; // A-Z
    for (unsigned char c = 97; c <= 122; ++c)
        t.data[c] = true; // a-z
    return t;
}();

constexpr float tier_distribution[static_cast<int>(LinkTierList::Valid_Count)] = {0.35, 0.25, 0.20,
                                                                                  0.15, 0.05};

class ParsedUrl {
  public:
    bool valid;
    Self::string_view service;
    Self::string_view host;
    Self::string_view port;
    Self::string_view path; // this path does NOT contain queries
    Self::string_view queries;

    // we use this instead of 5 strings for single allocation (new/delete) speed
    ParsedUrl(const Self::string &url)
        : valid(false), buf(Self::UniquePtr<char[]>::make(url.size() + 1)) {
        if (url.size() < HTTPS_LEN || !url.startsWith("https://")) {
            return;
        }
        memcpy(buf.get(), url.cstr(), url.size() + 1);
        valid = parse(url.size());
    }

    ParsedUrl(const Utf8 *url, size_t len)
        : valid(false), buf(Self::UniquePtr<char[]>::make(len + 1)) {
        if (len < HTTPS_LEN ||
            Self::string_view(reinterpret_cast<const char *>(url), HTTPS_LEN) != "https://") {
            return;
        }
        memcpy(buf.get(), url, len);
        buf[len] = '\0';
        valid = parse(len);
    }

    // disable all copying -> prevent string_views from becoming stale
    ParsedUrl(const ParsedUrl &) = delete;
    ParsedUrl &operator=(const ParsedUrl &) = delete;

    // moving is ok
    ParsedUrl(ParsedUrl &&) = default;
    ParsedUrl &operator=(ParsedUrl &&) = default;

  private:
    Self::UniquePtr<char[]> buf;

    /**
     * Creates a null-terminated view of each part
     * https://www.google.com:8080/resouceA?query=value
     * servc^       host     ^port^  path  ^  queries
     * these values are replaced with '\0'
     */
    bool parse(size_t url_len) {
        int prev = 0;
        int index = 0;

        // move to first ':'
        for (; buf[index] != '\0' && buf[index] != ':'; ++index) {
        };
        if (buf[index] == '\0') {
            return false;
        }
        service = Self::string_view(&buf[prev], index - prev);
        buf[index++] = '\0'; // replace ':'
        // skip "//"
        if (index + 1 < url_len && buf[index] == '/' && buf[index + 1] == '/') {
            index += 2;
        } else {
            return false;
        }
        prev = index;
        index += 3; // shortest hostname is smtg like a.b
        if (index >= url_len) {
            return false;
        }
        // move to either ':' for port, or '/' for path
        for (; buf[index] != '\0' && buf[index] != '/' && buf[index] != ':'; ++index) {
        };

        host = Self::string_view(&buf[prev], index - prev); // null-terminate later

        if (buf[index] == ':') {
            // found port
            buf[index++] = '\0'; // null-terminated host
            prev = index;
            // adv to start of path
            for (; buf[index] != '\0' && buf[index] != '/'; ++index) {
            };
            if (index == prev) {
                // colon but no port digits (e.g. "https://host:/path") -> use default
                port = Self::string_view(service.size() >= 5 && service[4] == 's' ? "443" : "80");
            } else {
                port = Self::string_view(&buf[prev], index - prev);
            }
        } else {
            // no port, default to https/http
            port = Self::string_view(service.size() >= 5 && service[4] == 's' ? "443" : "80");
        }
        buf[index++] = '\0'; // null-terminate host or port

        if (index >= url_len) {
            // end of url, no path found
            return true;
        }

        prev = index;
        for (; buf[index] != '\0' && buf[index] != '?'; ++index) {
        };
        path = Self::string_view(&buf[prev], index - prev);
        if (buf[index] != '?') {
            // no query string
            return true;
        }
        assert(buf[index] == '?');
        buf[index++] = '\0'; // ? -> '\0'
        prev = index;
        // rest are queries, and is alrdy null-terminated
        queries = Self::string_view(&buf[prev]);
        return true;
    }
};
