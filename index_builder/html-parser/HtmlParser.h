#pragma once

#include "HtmlTags.h"
#include "StringLib.h"
#include "VectorLib.h"
#include <array>
#include <cstdint>

// This is a simple HTML parser class.  Given a text buffer containing
// a presumed HTML page, the constructor will parse the text to create
// lists of words, title words and outgoing links found on the page.  It
// does not attempt to parse the entire the document structure.
//
// The strategy is to word-break at whitespace and HTML tags and discard
// most HTML tags.  Three tags require discarding everything between
// the opening and closing tag. Five tags require special processing.
//
// We will use the list of possible HTML element names found at
// https://developer.mozilla.org/en-US/docs/Web/HTML/Element +
// !-- (comment), !DOCTYPE and svg, stored as a table in HtmlTags.h.

// Here are the rules for recognizing HTML tags.
//
// 1. An HTML tag starts with either < if it's an opening tag or </ if it's
//    a closing token.  If it starts with < and ends with /> it is both.
//
// 2. The name of the tag must follow the < or </ immediately.  There can't
//    be any whitespace.
//
// 3. The name is terminated by whitespace, > or / and is case-insensitive.
//    The exception is <!--, which starts a comment and is not required
//    to be terminated.
//
// 4. If the name is terminated by whitepace, arbitrary text representing
//    various arguments may follow, terminated by a > or />.
//
// 5. If the name isn't on the list we recognize, we assume it's just
//    ordinary text.
//
// 6. Every token is taken as a word-break.
//
// 7. Most opening or closing tokens can simply be discarded.
//
// 8. <script>, <style>, and <svg> require discarding everything between the
//    opening and closing tag.  Unmatched closing tags are discarded.
//
// 9. <!--, <title>, <a>, <base> and <embed> require special processing.
//
//      <!-- is the beginng of a comment.  Everything up to the ending -->
//          is discarded.
//
//      <title> should cause all the words between the opening and closing
//          tags to be added to the titleWords vector rather than the default
//          words vector.  A closing </title> without an opening <title> is discarded.
//
//      <a> is expected to contain an href="...url..."> argument with the
//          URL inside the double quotes that should be added to the list
//          of links.  All the words in between the opening and closing tags
//          should be collected as anchor text associated with the link
//          in addition to being added to the words or titleWords vector,
//          as appropriate.  A closing </a> without an opening <a> is
//          discarded.
//
//     <base> may contain an href="...url..." parameter.  If present, it should
//          be captured as the base variable.  Only the first is recognized; any
//          others are discarded.
//
//     <embed> may contain a src="...url..." parameter.  If present, it should be
//          added to the links with no anchor text.

class Link {
  public:
    Self::string URL;
    Self::vector<Self::string> anchorText;

    Link(Self::string URL) : URL(URL) {}
};

class HtmlParser {
  public:
    uint16_t num_special_chars_in_title;
    uint16_t num_numbers_in_title;
    size_t original_html_size;
    Self::vector<Self::string> words, titleWords;
    Self::vector<Link> links;
    Self::string base;

    HtmlParser(const char *buffer, size_t length)
        : num_special_chars_in_title(0), num_numbers_in_title(0), original_html_size(length) {
        if (length == 0) {
            return;
        }
        parse(buffer, length);
    }

  private:
    bool isValidUrl(const char *start, const char *end) {
        static constexpr char https[] = "https://";
        static constexpr size_t https_len = 8;
        if (end - start < 14) // too short for https://xxx.xx
            return false;
        return memcmp(start, https, https_len) == 0;
    }

    void parse(const char *buffer, size_t length) {
        static constexpr auto ws_table = []() {
            std::array<bool, 256> t{};
            t['\t'] = true;
            t['\n'] = true;
            t['\v'] = true;
            t['\f'] = true;
            t['\r'] = true;
            t[' '] = true;
            return t;
        }();
        static constexpr auto title_normal = []() {
            std::array<bool, 256> t{};
            for (int c = 'a'; c <= 'z'; ++c)
                t[c] = true;
            for (int c = 'A'; c <= 'Z'; ++c)
                t[c] = true;
            return t;
        }();

        static constexpr auto title_numbers = []() {
            std::array<bool, 256> t{};
            for (int c = '0'; c <= '9'; ++c)
                t[c] = true;
            return t;
        }();

        bool in_link = false;
        bool in_title = false;
        bool in_tag = false;
        bool url_detected = false;
        bool discard_section = false;
        DesiredAction curr_action;
        const char *end = buffer + length;
        const char *prev_word_token = buffer;
        char prev_char;
        const char *p = buffer;

        auto isWhiteSpace = [](char c) { return ws_table[static_cast<unsigned char>(c)]; };

        auto advToTokenEnd = [&](const char *&c) {
            while (c < end && !(in_tag && *c == '>') && *c != '<' &&
                   !ws_table[static_cast<unsigned char>(*c)])
                ++c;
        };
        auto advToWordEnd = [&](const char *&c) {
            while (c < end && *c != '<' && !ws_table[static_cast<unsigned char>(*c)])
                ++c;
        };
        auto advToWordEndCountSpecial = [&](const char *&c) {
            while (c < end && *c != '<' && !ws_table[static_cast<unsigned char>(*c)]) {
                if (title_numbers[static_cast<unsigned char>(*c)]) {
                    ++num_numbers_in_title;
                } else if (!title_normal[static_cast<unsigned char>(*c)]) {
                    ++num_special_chars_in_title;
                }
                ++c;
            }
        };

        auto handlePreviousWord = [&](const char *start, const char *wend) {
            auto &curr_vec = in_title ? titleWords : words;
            if (prev_word_token == start - 1 && !curr_vec.empty()) {
                curr_vec.back().append(start, wend - start);
                if (in_link && url_detected)
                    links.back().anchorText.back().append(start, wend - start);
            } else {
                curr_vec.emplaceBack(start, wend - start);
                if (in_link && url_detected)
                    links.back().anchorText.emplaceBack(start, wend - start);
            }
            prev_word_token = wend - 1;
        };

#define returnPtrIfEnd(c)                                                                          \
    if (c >= end)                                                                                  \
        return;

        for (;;) {
            prev_char = *p++;
            returnPtrIfEnd(p);
            if (prev_char == '>' && in_tag) {
                in_tag = false;
                if (*(p - 2) == '/' &&
                    (curr_action == DesiredAction::Embed || curr_action == DesiredAction::Base))
                    in_link = false;
            }
            if (isWhiteSpace(*p) || *p == '<')
                continue;

            if (prev_char == '<') {
                in_tag = true;
                if (*p != '/') { // opening tag
                    if (discard_section) {
                        continue;
                    }
                    const char *start = p;
                    if (start + 2 < end && *start == '!' && *(start + 1) == '-' &&
                        *(start + 2) == '-') {
                        p += 3;
                    } else {
                        advToTokenEnd(p);
                        returnPtrIfEnd(p);
                        if (*p == '>' && *(p - 1) == '/')
                            --p;
                    }
                    curr_action = LookupPossibleTag(start, p);
                    switch (curr_action) {
                    case DesiredAction::Comment:
                        while (++p < end)
                            if (*p == '>' && *(p - 1) == '-' && *(p - 2) == '-')
                                break;
                        in_tag = false;
                        break;
                    case DesiredAction::Anchor:
                    case DesiredAction::Base:
                    case DesiredAction::Embed:
                        in_link = true;
                        break;
                    case DesiredAction::Title:
                        in_title = true;
                        break;
                    case DesiredAction::Discard:
                        break;
                    case DesiredAction::DiscardSection:
                        discard_section = true;
                        break;
                    case DesiredAction::OrdinaryText:
                        in_tag = false;
                        --start;
                        advToWordEnd(p);
                        handlePreviousWord(start, p);
                        break;
                    }
                } else { // closing tag
                    const char *start = ++p;
                    advToTokenEnd(p);
                    returnPtrIfEnd(p);
                    curr_action = LookupPossibleTag(start, p);
                    if (discard_section) {
                        if (curr_action == DesiredAction::DiscardSection)
                            discard_section = false;
                        continue;
                    }
                    switch (curr_action) {
                    case DesiredAction::Anchor:
                    case DesiredAction::Base:
                    case DesiredAction::Embed:
                        in_link = false;
                        url_detected = false;
                        break;
                    case DesiredAction::Title:
                        in_title = false;
                        break;
                    case DesiredAction::OrdinaryText:
                        in_tag = false;
                        start -= 2;
                        advToWordEnd(p);
                        handlePreviousWord(start, p);
                        break;
                    default:
                        break;
                    }
                }
                continue;
            }

            if (discard_section) {
                continue;
            }

            const char *token_start = p;
            if (in_tag) {
                if (in_link) {
                    const char *curr_comp;
                    uint32_t prefix_len;
                    switch (curr_action) {
                    case DesiredAction::Base:
                        if (!base.empty())
                            continue;
                        [[fallthrough]];
                    case DesiredAction::Anchor:
                        curr_comp = "href=\"";
                        prefix_len = 6;
                        break;
                    case DesiredAction::Embed:
                        curr_comp = "src=\"";
                        prefix_len = 5;
                        break;
                    default:
                        advToTokenEnd(p);
                        continue;
                    }
                    if (end - p <= prefix_len || memcmp(p, curr_comp, prefix_len) != 0) {
                        advToTokenEnd(p);
                        continue;
                    }
                    const char *url_start = p + prefix_len;
                    const char *url_end = url_start;
                    while (url_end < end && *url_end != '"')
                        ++url_end;
                    if (url_start >= url_end) {
                        continue;
                    }
                    p = url_end + 1;

                    if (curr_action == DesiredAction::Base) {
                        base = std::string(url_start, url_end - url_start);
                    } else {
                        if (isValidUrl(url_start, url_end)) {
                            url_detected = true;
                            links.emplaceBack(std::string(url_start, url_end - url_start));
                        }
                    }
                } else {
                    advToTokenEnd(p);
                }
            } else {
                if (in_title) {
                    advToWordEndCountSpecial(p);
                    titleWords.emplaceBack(token_start, p - token_start);
                } else {
                    advToWordEnd(p);
                    words.emplaceBack(token_start, p - token_start);
                }
                if (in_link && url_detected)
                    links.back().anchorText.emplaceBack(token_start, p - token_start);
                prev_word_token = p - 1;
            }
        }
    }
};