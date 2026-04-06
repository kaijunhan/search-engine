#pragma once

#include "StringLib.h"
#include "VectorLib.h"

class Link {
  public:
    Self::string URL;
    Self::vector<Self::string> anchorText;

    Link(Self::string &&URL) : URL(std::move(URL)) {}
};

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

constexpr BoolTable ws_table = make_table({'\t', '\n', '\v', '\f', '\r', ' '});
constexpr BoolTable ws_or_tag_table = make_table({'\t', '\n', '\v', '\f', '\r', ' ', '<'});

inline bool hasService(const char *start, const char *end) {
    static constexpr char http[] = "http";
    static constexpr size_t http_len = 4;
    return memcmp(start, http, http_len) == 0;
}

// REQUIRES: hasService returns true on the range
inline bool isPredictedHttps(const char *start, const char *end) {
    static constexpr char https[] = "s://";
    static constexpr size_t offset = 4;
    static constexpr size_t https_len = 4;
    if (end - start < 14) // too short for https://xxx.xx
        return false;
    return memcmp(start + offset, https, https_len) == 0;
}