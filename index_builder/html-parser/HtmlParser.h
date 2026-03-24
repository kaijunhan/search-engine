#pragma once

#include "HtmlTags.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "types.h"
#include <iostream>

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
    size_t original_html_size;
    Self::vector<Self::string> words, titleWords;
    Self::vector<Link> links;
    Self::string base;

  private:
    bool isValidUrl(const Self::string &url) {
        if (url.size() < 12 || url.find("https://") != 0) {
            return false; // too short for https://x.xx
        }
        return true;
    }

    void parse(const char *buffer, size_t length) {
#define isWhiteSpace(c) (c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f' || c == '\v')

#define isComment(c)                                                                               \
    (c >= buffer + 4 && *(c - 1) == '-' && *(c - 2) == '-' && *(c - 3) == '!' && *(c - 4) == '<')

        /*
        FIXME: Extra check added while debugging to stop if we are to encounter end-brace for
        opening tag. Specifically handles case where we have something like this: <p>I hate state
        machines.<br/></p>
        */
#define isEndBrace(c) ((c + 1) < end && *c == '/' && *(c + 1) == '>')

        /*
        FIXME: Changed *c != '>' to !(in_tag && *c=='>').
        Check added because our parser was going past '>' tokens when they weren't inside of a tag
        Example is <p> This is a random example >> </p>
        */

#define advancePtrToTokenEnd(c)                                                                    \
    while (c < end && !(in_tag && *c == '>') && *c != '<' && !(isWhiteSpace(*c)) &&                \
           !isComment(c) && !isEndBrace(c)) {                                                      \
        ++c;                                                                                       \
    }

#define advancePtrToOrdinaryTokenEnd(c)                                                            \
    while (c < end && *c != '<' && !(isWhiteSpace(*c))) {                                          \
        ++c;                                                                                       \
    }

#define returnPtrIfEnd(c)                                                                          \
    if (c >= end) {                                                                                \
        return;                                                                                    \
    }

#define handlePreviousWord(start)                                                                  \
    auto &curr_vec = in_title ? titleWords : words;                                                \
    if (prev_word_token == (start - 1) && !curr_vec.empty()) {                                     \
        curr_vec.back().append(start, p - start);                                                  \
        if (in_link && url_detected) {                                                             \
            links.back().anchorText.back().append(start, p - start);                               \
        }                                                                                          \
    } else {                                                                                       \
        curr_vec.emplaceBack(start, p - start);                                                    \
        if (in_link && url_detected) {                                                             \
            links.back().anchorText.emplaceBack(start, p - start);                                 \
        }                                                                                          \
    }                                                                                              \
    prev_word_token = p - 1;

        bool in_link = false;
        bool in_title = false;
        bool in_tag = false;
        /*
        FIXME: Added one more boolean to account for link tags with no links in them

        For example, suppose we had something like <a id="25519"> some anchor text </a>,
        we don't want to append anchor text to the back of the link vector, because the
        back of the link vector was not updated since we didn't find an href in this anchor tag
        */
        bool url_detected = false;
        bool discard_section = false;
        DesiredAction curr_action;
        const char *end = buffer + length;
        const char *prev_word_token =
            buffer; // used to determine whether text is appended or emplaced back

        char prev_char;
        const char *p = buffer;
        //<complete-bullshit-tag><more-complete-bullshit-tag>
        for (;;) {
            prev_char = *p++;
            returnPtrIfEnd(p);
            if (prev_char == '>' && in_tag) { // end of a tag
                in_tag = false;
                if (*(p - 2) == '/' &&
                    (curr_action == DesiredAction::Embed || curr_action == DesiredAction::Base)) {
                    in_link = false;
                }
            }
            if (isWhiteSpace(*p) || *p == '<') // ignore these cases
            {
                continue;
            }
            // Case where we have a tag, *p is possibly on the tag itself or on '/'
            if (prev_char == '<') {
                in_tag = true;
                if (*p != '/') { // opening tag: <
                    if (discard_section) {
                        continue;
                    }
                    const char *start = p;

                    advancePtrToTokenEnd(p);
                    returnPtrIfEnd(p);

                    curr_action = LookupPossibleTag(start, p);
                    switch (curr_action) {
                    case DesiredAction::Comment:
                        // advance until we find the end of a comment (-->)
                        while (++p < end) {
                            if (*p == '>' && *(p - 1) == '-' && *(p - 2) == '-') {
                                break;
                            }
                        }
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
                    case DesiredAction::OrdinaryText: {
                        in_tag = false;
                        --start;
                        advancePtrToOrdinaryTokenEnd(p);
                        handlePreviousWord(start);
                        break;
                    }
                    }
                } else { // closing tag: </
                    const char *start = ++p;
                    advancePtrToTokenEnd(p);
                    returnPtrIfEnd(p);
                    curr_action = LookupPossibleTag(start, p);
                    if (discard_section) {
                        if (curr_action == DesiredAction::DiscardSection) {
                            discard_section = false;
                        }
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
                    case DesiredAction::OrdinaryText: {
                        in_tag = false;
                        start -= 2;
                        advancePtrToOrdinaryTokenEnd(p);
                        handlePreviousWord(start);
                        break;
                    }
                    }
                }
                continue;
            }

            if (discard_section) {
                continue;
            }

            // We have a word
            const char *token_start = p;
            if (curr_action == DesiredAction::OrdinaryText) {
                advancePtrToOrdinaryTokenEnd(p);
            } else {
                advancePtrToTokenEnd(p);
            }

            if (in_tag) // We are parsing parameters of the tag
            {
                /*
                If we have a link-type tag, then we search for href/src="..."
                If we encounter '>', then we set in_tag = false
                */
                if (in_link) {
                    static char href_comp[] = "href=\"";
                    static char src_comp[] = "src=\"";

                    char *curr_comp = nullptr;

                    switch (curr_action) {
                    case DesiredAction::Base:
                        if (!base.empty()) {
                            continue;
                        } // fall through if empty
                    case DesiredAction::Anchor:
                        curr_comp = href_comp;
                        break;
                    case DesiredAction::Embed:
                        curr_comp = src_comp;
                        break;
                    default:
                        continue;
                    }
                    const char *link_end = p;
                    while (token_start < link_end && *link_end != '\"') {
                        --link_end;
                    }

                    if (token_start >= link_end) {
                        continue;
                    }

                    while (*curr_comp != '\0' && *curr_comp == *token_start) {
                        curr_comp++;
                        token_start++;
                    }
                    if (*curr_comp != '\0') {
                        continue;
                    }
                    //<a href="google.com"> anchor text </a>
                    //<base href="google.com"/>
                    if (curr_action == DesiredAction::Base) {
                        base = Self::string(token_start, link_end - token_start);
                    } else {

                        /*
                        FIXME: Extra check added here to make sure that we don't add empty links
                        We don't want to add the following empty link: <a href=""> something <a/>
                        */
                        if (token_start < link_end) {
                            url_detected = true;
                            links.emplaceBack(Self::string(token_start, link_end - token_start));
                        }
                    }
                }
            } else { // Parsing the actual section <^^^>***</>
                // <a href="google.com"> <p> Text </p> </a>
                if (in_link && url_detected) {
                    links.back().anchorText.emplaceBack(token_start, p - token_start);
                }
                if (in_title) {
                    titleWords.emplaceBack(token_start, p - token_start);
                } else {
                    words.emplaceBack(token_start, p - token_start);
                }
                prev_word_token = p - 1;
            }
        }
    }

  public:
    // The constructor is given a buffer and length containing
    // presumed HTML.  It will parse the buffer, stripping out
    // all the HTML tags and producing the list of words in body,
    // words in title, and links found on the page.

    //<p> <a>

    HtmlParser(const char *buffer, size_t length)
        : original_html_size(length) // YOUR CODE HERE
    {
        if (length == 0) {
            return;
        }

        parse(buffer, length);

        // filter links
        Self::vector<Link> filtered;
        filtered.reserve(links.size());
        for (auto &link : links) {
            if (isValidUrl(link.URL)) {
                filtered.pushBack(std::move(link));
            }
        }
        links = std::move(filtered);
    }
};