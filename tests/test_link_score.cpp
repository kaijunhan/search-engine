#include "types.h"
#include "utils.h"
#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

int main() {
    struct TestLink {
        std::string url;
        LinkTierList tld_tier;
    };

    std::vector<TestLink> links = {
        {"https://www.usa.gov/", LinkTierList::S_tier},
        {"https://www.harvard.edu/", LinkTierList::S_tier},
        {"https://www.mit.edu/", LinkTierList::S_tier},
        {"https://www.google.com/", LinkTierList::A_tier},
        {"https://www.wikipedia.org/", LinkTierList::A_tier},
        {"https://www.example.io/", LinkTierList::B_tier},
        {"https://www.example.biz/", LinkTierList::C_tier},
        {"https://www.example.xyz/", LinkTierList::C_tier},
        {"https://www.unknown.tld/", LinkTierList::D_tier},
        {"https://www.deep.com/a/b/c/d/e/f/g/h/i/j/k", LinkTierList::A_tier},
        {"https://www.percent.com/%20%21%2A", LinkTierList::A_tier},
        // Major news sites from output.txt
        {"https://www.nytimes.com", LinkTierList::A_tier},
        {"https://www.washingtonpost.com", LinkTierList::A_tier},
        {"https://www.theguardian.com", LinkTierList::A_tier},
        {"https://www.bbc.com", LinkTierList::A_tier},
        {"https://www.reuters.com", LinkTierList::A_tier},
        {"https://www.apnews.com", LinkTierList::A_tier},
        {"https://www.bloomberg.com", LinkTierList::A_tier},
        {"https://www.wsj.com", LinkTierList::A_tier},
        {"https://www.ft.com", LinkTierList::A_tier},
        {"https://www.economist.com", LinkTierList::A_tier},
        {"https://www.theatlantic.com", LinkTierList::A_tier},
        {"https://www.newyorker.com", LinkTierList::A_tier},
        {"https://www.vox.com", LinkTierList::A_tier}};
    for (const auto &link : links) {
        uint8_t url_length = link.url.size();
        uint8_t resource_nest_measure = std::count(link.url.begin(), link.url.end(), '/');
        uint8_t non_ascii_chars = 0;
        uint8_t non_alphanum_chars = 0;
        uint8_t query_size = 0;
        uint8_t bad_percent_encoded = 0;
        // Simple non-alphanum and non-ascii count
        for (char c : link.url) {
            if (static_cast<unsigned char>(c) >= 128)
                ++non_ascii_chars;
            else if (!(ascii_alphanum_table[static_cast<unsigned char>(c)] || c == '.' ||
                       c == ':' || c == '/' || c == '?'))
                ++non_alphanum_chars;
        }
        // Count percent encodings
        for (size_t i = 0; i + 2 < link.url.size(); ++i) {
            if (link.url[i] == '%')
                ++bad_percent_encoded;
        }
        float score =
            calc_linkdata_score(url_length, link.tld_tier, resource_nest_measure, non_ascii_chars,
                                non_alphanum_chars, query_size, bad_percent_encoded);
        std::cout << "URL: " << link.url << "\n  tld_tier: " << static_cast<int>(link.tld_tier)
                  << "\n  url_length: " << (int)url_length
                  << "\n  resource_nest_measure: " << (int)resource_nest_measure
                  << "\n  non_ascii_chars: " << (int)non_ascii_chars
                  << "\n  non_alphanum_chars: " << (int)non_alphanum_chars
                  << "\n  query_size: " << (int)query_size
                  << "\n  bad_percent_encoded: " << (int)bad_percent_encoded
                  << "\n  score: " << score << "\n\n";
    }
    return 0;
}
