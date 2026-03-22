#pragma once

#include "string_lib/StringLib.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <ostream>

using WordPosition = std::size_t;
using Fileoffset = std::size_t;
using DocumentNumber = uint32_t;

enum class TokenType : char {
    Url = '#',
    Title = '@',
    AnchorText = '$',
    EndOfDoc = '%',
};

enum class LinkTierList : int { S_tier = 0, A_tier, B_tier, C_tier, D_tier, Valid_Count, Discard };

inline LinkTierList generateTier() {
    uint32_t number = rand() % 100;
    /*
    Adjust probabilities as needed
    Current probabilities are:
    S-tier: 35%
    A-tier: 25%
    B-tier: 20%
    C-tier: 15%
    D-tier: 5%
    */
    if (number < 35) {
        return LinkTierList::S_tier;
    }
    if (number < 60) {
        return LinkTierList::A_tier;
    }
    if (number < 80) {
        return LinkTierList::B_tier;
    }
    if (number < 95) {
        return LinkTierList::C_tier;
    }
    return LinkTierList::D_tier;
}

inline Self::string toString(const LinkTierList &tier) {
    switch (tier) {
    case LinkTierList::S_tier:
        return "S_tier";
    case LinkTierList::A_tier:
        return "A_tier";
    case LinkTierList::B_tier:
        return "B_tier";
    case LinkTierList::C_tier:
        return "C_tier";
    case LinkTierList::D_tier:
        return "D_tier";
    case LinkTierList::Valid_Count:
        return "ValidCount";
    case LinkTierList::Discard:
        return "Discard";
    default:
        return "Unknown";
    }
}

inline std::ostream &operator<<(std::ostream &os, const LinkTierList &tier) {
    os << toString(tier);
    return os;
}

/**
Class to represent static score data and links
Encodes and decodes link to reduce size when writing/reading to buffer
writes as: [ data ][ link ]
[ data ]: any static score related data like distance from seed list
[ link ]: <s><stripped url>
*/
class LinkData {
  public:
    LinkData(uint8_t dist, const Self::string &url) : dist_from_seed(dist), link(url) {};
    LinkData(uint8_t dist, Self::string &&url) : dist_from_seed(dist), link(url) {};

    /**
    Read encoded LinkData from buffer
    */
    LinkData(const char *buffer, uint32_t size) : dist_from_seed(0), link() {
        assert(buffer && size > 0);
        dist_from_seed = *buffer++;
        size--;
        link.reserve(8 + size);
        link = "https://"; // always treat as https
        link.append(buffer, size);
    }

    /**
     * Write encoded LinkData into buffer if possible and return total size in bytes written
     */
    uint32_t write(char *buffer, const char *end) const {
        assert(buffer && end);
        const bool is_https = (link[4] == 's');
        const uint32_t prefix_len = is_https ? HTTPS_LEN : HTTP_LEN;
        const uint32_t size_to_write =
            static_cast<uint32_t>(sizeof(dist_from_seed) + link.size() - prefix_len);

        if (buffer + size_to_write > end) {
            return 0;
        }

        *buffer++ = dist_from_seed;

        std::copy(link.begin() + prefix_len, link.end(), buffer);
        return size_to_write;
    }

    uint32_t encodingSize() const {
        const bool is_https = (link.size() > 4 && link[4] == 's');
        const uint32_t prefix_len = is_https ? HTTPS_LEN : HTTP_LEN;
        if (link.size() <= prefix_len) {
            return 0; // malformed link
        }
        return static_cast<uint32_t>(sizeof(dist_from_seed) + link.size() - prefix_len);
    }

    LinkTierList getLinkTier() const { return LinkTierList::S_tier; } // TODO

    Self::string_view getHostname() const {
        const uint32_t prefix_len = (link.size() > 4 && link[4] == 's') ? HTTPS_LEN : HTTP_LEN;
        size_t host_end = link.find('/', prefix_len);
        if (host_end == Self::string::npos) {
            host_end = link.size();
        }
        return {link.cstr() + prefix_len, host_end - prefix_len};
    }

    // we use accessors to keep class variables constant
    constexpr const uint8_t getDist() const { return dist_from_seed; }
    constexpr const Self::string &getLink() const { return link; }

    friend std::ostream &operator<<(std::ostream &os, const LinkData &data) {
        os << "Distance: " << static_cast<int>(data.dist_from_seed) << ", Link: " << data.link;
        return os;
    }

  private:
    uint8_t dist_from_seed;
    Self::string link;
    static constexpr uint32_t HTTPS_LEN = 8; // https:// (8)
    static constexpr uint32_t HTTP_LEN = 7;  // http:// (7)
};
