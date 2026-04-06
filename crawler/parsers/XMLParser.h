#pragma once

#include "StringLib.h"
#include "parser_types.h"

class XMLParser {
  public:
    bool valid;
    Self::vector<Link> links;

    static inline const Self::string_view loc_tag_open = "<loc"; // handle "<loc > or more"
    static inline const Self::string_view end_loc_tag = "</loc>";

    XMLParser(const Self::string &xml_content) : valid(true) {
        links.reserve(32);
        valid = parse(xml_content);
    }

  private:
    bool parse(const Self::string &xml_content) {
        const char *base = xml_content.data();
        size_t curr_pos = 0;

        while (curr_pos < xml_content.size()) {
            auto candidate = xml_content.find(loc_tag_open, curr_pos);
            if (candidate == Self::string::npos) {
                return links.size() > 0;
            }
            auto tag_end = xml_content.find('>', candidate + loc_tag_open.size());
            if (tag_end == Self::string::npos) {
                return links.size() > 0;
            }

            auto end_pos = xml_content.find(end_loc_tag, tag_end + 1);
            if (end_pos == Self::string::npos) {
                return links.size() > 0;
            }

            const char *begin = base + tag_end + 1;
            const char *end = base + end_pos;

            // trim leading and trailing whitespace
            while (begin < end && ws_table[static_cast<unsigned char>(*begin)]) {
                ++begin;
            }
            while (end > begin && ws_table[static_cast<unsigned char>(*(end - 1))]) {
                --end;
            }
            if (hasService(begin, end) && isPredictedHttps(begin, end)) {
                links.emplaceBack(Self::string{begin, end});
            }

            curr_pos = end_pos + end_loc_tag.size();
        }
        return links.size() > 0;
    }
};