// RobotsTxt.cpp
//
// Nicole Hamilton, nham@umich.edu

// This is a starter file for an implementation of the RobotsTxt class
// described in RobotsTxt.h.
//
// The RobotsTxt class can compile a robots.txt file and then determine whether
// access is allowed or disallowed for a given user agent and URL or path.  It
// will also extract any Sitemaps.

// This starter file a little more "paint by numbers" than I'd have liked but I
// wanted to keep the task reasonable.  And, it's only a suggestion. You do not
// have to use any of this code to pass the Autograder, so long as your
// implementation matches the interface definition in RobotsTxt.h.

#include "Robots.h"
#include "smart_ptr.h"
#include "types.h"
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>

constexpr std::array<int, 256> BuildHexLiteralTable() {
    std::array<int, 256> table{};

    for (size_t i = 0; i < table.size(); ++i) {
        table[i] = -1;
    }

    for (unsigned char c = '0'; c <= '9'; ++c) {
        table[c] = c - '0';
    }
    for (unsigned char c = 'a'; c <= 'f'; ++c) {
        table[c] = c - 'a' + 10;
    }
    for (unsigned char c = 'A'; c <= 'F'; ++c) {
        table[c] = c - 'A' + 10;
    }

    return table;
}

constexpr auto hexLiteralTable = BuildHexLiteralTable();

int HexLiteralCharacter(char c) {
    // If c contains the Ascii code for a hex character, return the
    // binary value; otherwise, -1.

    return hexLiteralTable[static_cast<unsigned char>(c)];
}

Self::UniquePtr<Utf8[]> UrlDecode(const Utf8 *path) {
    // Unencode any %xx encodings of characters in the path but
    // this variation leaves %2f "/" encodings unchanged.

    // (Unencoding can only shorten a string or leave it unchanged.
    // It never gets longer.)

    // Caller responsibility to delete [ ] the returned string.

    auto decode = Self::UniquePtr<Utf8[]>::make(strlen((const char *)path) + 1);
    Utf8 *t = decode.get(), c, d;

    while ((c = *path++) != 0)
        if (c == '%') {
            c = *path;
            if (c) {
                d = *++path;
                if (d) {
                    int i, j, hex;
                    i = HexLiteralCharacter(c);
                    j = HexLiteralCharacter(d);
                    hex = (i << 4 | j);
                    if (hex >= 0 && hex != '/') {
                        path++;
                        *t++ = (Utf8)hex;
                    } else {
                        // If the two characters following the %
                        // aren't both hex digits, or if it's a %2f
                        // encoding of a /, treat as literal text.

                        *t++ = '%';
                        path--;
                    }
                }
            }
        } else
            *t++ = c;

    // Terminate the string.
    *t = 0;

    return decode;
}

//
// Robots.txt syntax
//

// <robots.txt> ::= <Line> { <Line > }
// <Line>  ::= { <blank line> | '#" <abitrary text> | <Rule> | <Sitemap> } <LineEnd>
// <Rule> ::= <UserAgent> { <UserAgent> } <Directive> { <Directive> }
// <UserAgent> ::= "User-agent:" <name>
// <Directive> ::= <Permission> <path> | <CrawlDelay>
// <Permission> = "Allow:" | "Disallow:"
// <wildcard> ::= <a string that may contain *>
// <Crawl-delay> ::= "Crawl-delay:" <integer>
// <Sitemap> ::= "Sitemap:" <path>

//
// Tokenizing
//

const Utf8 UserAgentString[] = "user-agent:", AllowString[] = "allow:",
           DisallowString[] = "disallow:", CrawlDelayString[] = "crawl-delay:",
           SitemapString[] = "sitemap:";

bool MatchKeyword(const Utf8 *keyword, const Utf8 **start, const Utf8 *bound) {
    // Try to match and consume this keyword from the input pointed to by
    // *start.  If there's a match, advance the start pointer to the next input
    // character after the matched keyword and return true.
    //
    // keyword is null-terminated string already in lower-case to be matched
    // case-independent against the start of the input text.

    //* YOUR CODE HERE. done
    const Utf8 *s = *start;
    const Utf8 *k = keyword;
    while (*k) {
        if (s >= bound || tolower(*s) != *k) {
            return false;
        }
        ++s;
        ++k;
    }
    *start = s;
    return true;
}

StatementType Identify(const Utf8 **start, const Utf8 *bound) {
    // Recognize User-agent, Allow, Disallow, Crawl-delay and
    // Sitemap statements beginning at *start.  Reject blank lines,
    // comments and invalid lines as Invalid.  If a match is found,
    // the text is consumed and *start is updated  to just past the
    // match.

    //* YOUR CODE HERE. done
    const Utf8 *s = *start;

    while (s < bound && isspace(*s)) { //* whitespace
        ++s;
    }

    if ((s >= bound || *s == '\n') || *s == '#') { //* reject blank line, ignore comments
        *start = s;
        return InvalidStatement;
    }

    if (MatchKeyword(UserAgentString, &s, bound)) {
        *start = s;
        return UserAgentStatement;
    }
    if (MatchKeyword(AllowString, &s, bound)) {
        *start = s;
        return AllowStatement;
    }
    if (MatchKeyword(DisallowString, &s, bound)) {
        *start = s;
        return DisallowStatement;
    }
    if (MatchKeyword(CrawlDelayString, &s, bound)) {
        *start = s;
        return CrawlDelayStatement;
    }
    if (MatchKeyword(SitemapString, &s, bound)) {
        *start = s;
        return SitemapStatement;
    }

    // *start = s; //! no match - do we still advance or not??
    return InvalidStatement;
}

Self::UniquePtr<Utf8[]> GetArgument(const Utf8 **start, const Utf8 *bound) {
    // Extract the argument from the input by skipping white space,
    // then taking anything not white space.  Return it as a string
    // on the heap.  Caller responsibility to delete.
    //
    // *start is updated to just past the last character consumed.

    //* YOUR CODE HERE. done
    // eg Disallow: /foo/bar --> extract /foo/bar

    const Utf8 *s = *start;

    while (s < bound && isspace(*s)) { //* skip front whitespace
        ++s;
    }

    const Utf8 *begin = s;

    while (s < bound && !isspace(*s)) { //* go until whitespace
        ++s;
    }

    int len = s - begin;

    auto result = Self::UniquePtr<Utf8[]>::make(len + 1);
    for (auto i = 0; i < len; ++i) {
        result[i] = begin[i];
    }
    result[len] = '\0';

    *start = s;
    return result;
}

const Utf8 *NextLine(const Utf8 **start, const Utf8 *bound) {
    // Consume everything up to the beginning of the next line,
    // updating *start, and return a pointer to it.

    //* YOUR CODE HERE. CHECK
    const Utf8 *s = *start;
    while (s < bound && *s != '\n') {
        ++s;
    }
    if (s < bound) {
        ++s; //* because i need to go to the next line, so ++ to consume the /n?
    }
    *start = s;
    return *start;
}

StatementType GetStatement(const Utf8 **start, const Utf8 *bound,
                           Self::vector<Self::string> &sitemap) {
    // Find the next valid User-agent, Allow, Disallow, or Crawl-delay
    // statement and return the statement type.  Return InvalidStatement if
    // none are found. At entry, assume *start is pointing at the beginning of
    // a line.
    //
    // Skip over any comments, blank lines, or invalid statements as
    // necessary.
    //
    // Sitemap statements are recognized here and the argument URL is added to
    // the sitemap vector, but otherwise skipped because they're global, and
    // don't affect how rules are parsed.

    // YOUR CODE HERE. done
    while (*start < bound) {
        StatementType type = Identify(start, bound);

        if (type == SitemapStatement) {
            auto arg = GetArgument(start, bound);
            sitemap.pushBack(Self::string((char *)arg.get()));
            NextLine(start, bound);
        } else if (type == InvalidStatement) {
            NextLine(start, bound);
        } else {
            return type;
        }
    }

    return InvalidStatement;
}

Directive *Directive::Match(const Utf8 *path) { return wildcard.Match(path) ? this : nullptr; }

// If more than one directive applies based on the path, choose the one
// which is
//
// 1. More specific, i.e., matches more characters in the URL, which we
//    will measure as the number of literal (non-wildcard) bytes in the path.
// 2. Ends in a $.
// 3. Less restrictive, i.e., choose allow over disallow.
// 4. Matches a literal User-Agent name, not just *.
//
// This means they can be sorted on a list when compiling a rule for a given
// set of User-Agents; we can take the first one that matches.  But they
// will still need to be compared if the match different User-agents.

Directive::Directive(const StatementType type, const Utf8 **start, const Utf8 *bound)
    : type(type), wildcard(start, bound) {}

bool Wildcard::Match(const Utf8 *wildcard, const Utf8 *path) {
    // Return true if the path matches the wildcard.
    //
    // Assumes the original URL has been parsed, service, host,
    // port, and any initial slash have been stripped away.
    // path is what remains and has been URL decoded already.
    //
    // If with either wildcard or path is null, return false.

    // YOUR CODE HERE. done
    if (!wildcard || !path)
        return false;

    const Utf8 *wild_ptr = wildcard;
    const Utf8 *path_ptr = path;
    const Utf8 *wild_star = nullptr;
    const Utf8 *checkpoint = nullptr;

    while (*path_ptr) {
        if (*wild_ptr == '\0') {      // wildcsard entirely used
            return !endsInDollarSign; // return false if this is not an exact mathc because we
                                      // still have path left to check
        } else if (*wild_ptr == '*') {
            wild_star = ++wild_ptr;
            checkpoint = path_ptr;
        } else if (*wild_ptr == *path_ptr) {
            wild_ptr++;
            path_ptr++;
        } else if (wild_star) { // if thers still a wildcard
            wild_ptr = wild_star;
            path_ptr = ++checkpoint;
        } else { // if mismatch and no wildcard
            return false;
        }
    }

    // what if we have wildcard left
    // skip all wildcards
    while (*wild_ptr == '*') {
        ++wild_ptr;
    }

    return *wild_ptr == '\0';
}

/*
   Match(/foo/tessalee, /foo/t*ssalee) - match!

   Match(/foo/tessalee, /foo/t*lee) - match!
pg
   Match(/foo/tezsalee, /foo/t*ssalee) - no match :(
   /foo/ *ze*bra

   /foo/t*     /foo/tessalee
   /foo/t*$

   wild /foobar/tessa
   path /foo
   /tmp/              /tmp               no

*/

Wildcard::Wildcard(const Utf8 **start, const Utf8 *bound) {
    // Create a wildcard using the argument immediately
    // following in the input stream.
    //
    // 1. Get the argument.
    // 2. Discard any initial / and create a URL-decoded version.
    // 3. Count how many literal bytes there are.
    // 4. Note the length and whether it ends in $.
    // 5. Discard the original version as no longer needed.

    // YOUR CODE HERE. done
    auto arg = GetArgument(start, bound); // 1 get arg
    if (!arg) {
        length = literalBytes = 0;
        endsInDollarSign = false;
        return;
    }

    // 2 discard /, create url decoded version
    wildcard = UrlDecode(arg[0] == '/' ? &arg[1] : arg.get());

    // 3. Count how many literal bytes there are.
    length = strlen((const char *)wildcard.get());
    literalBytes = 0;
    for (size_t i = 0; i < length; i++) {
        if (wildcard[i] != '$' && wildcard[i] != '*') {
            literalBytes++;
        }
    }

    // 4. Note the length and whether it ends in $.
    endsInDollarSign = (length > 0 && wildcard[length - 1] == '$');

    if (endsInDollarSign) {
        wildcard[length - 1] = '\0';
        length--;
    }
}

bool Wildcard::Match(const Utf8 *path) { return Match(wildcard.get(), path); }

bool MoreSpecific(const Wildcard *a, const Wildcard *b) {
    // Return true if a is more specific than b.

    return a->literalBytes > b->literalBytes ||
           a->literalBytes == b->literalBytes && a->endsInDollarSign && !b->endsInDollarSign;
}

/*
wild = foo/ *tessa$
path = foo/leetessa
path = foo/leeeeeetessa
*/

bool TakesPriority(const Directive *a, const Directive *b) {
    // Return true if a takes priority over b, meaning a is more specific
    // or less restrictivethan b.

    return MoreSpecific(&a->wildcard, &b->wildcard) ||
           a->type == AllowStatement && b->type == DisallowStatement;
}

//
// RobotsTxt methods.
//

void RobotsTxt::AddDirective(const StatementType type, const Utf8 **start, const Utf8 *bound) {
    // An Allow or Disallow directive been found.  Create one with the
    // path specified as the next argument on the input and insertion sort
    // it into the list.

    auto d = Self::UniquePtr<Directive>::make(type, start, bound);
    auto it = directives.begin();
    for (; it != directives.end(); ++it) {
        if (TakesPriority(d.get(), (*it).get()))
            break;
    }
    directives.insert(it, std::move(d));
}

void RobotsTxt::AddCrawlDelay(const Utf8 **start, const Utf8 *bound) {
    // A Crawl-delay statement has been found.  Read the argument
    // and attempt to convert to aninteger with atoi( ).  If it's
    // larger than current delay, use the new value.

    //  YOUR CODE HERE. done
    auto arg = GetArgument(start, bound);
    if (!arg)
        return;

    int delay = atoi((const char *)arg.get());

    if (delay > crawlDelay) { // comes from rule
        crawlDelay = delay;
    }
}

// Constructor to parse the robots.txt file contents into a
// set of rules and sitemaps.

RobotsTxt::RobotsTxt(const Utf8 *robotsTxt, const size_t length) {
    const Utf8 *p = robotsTxt, *bound = p + length;
    StatementType type = InvalidStatement;

    // Skip over any byte order mark.
    if (strncmp((const char *)Utf8BOMString, (const char *)p, sizeof(Utf8BOMString)) == 0)
        p += sizeof(Utf8BOMString);

    // Skip over everything until a User-agent: is found.
    while (p < bound && (type = GetStatement(&p, bound, sitemap)) != UserAgentStatement) {
        NextLine(&p, bound);
    }

    if (p >= bound)
        return; // no user-agent found at all

    // process rules — look for * user agent
    while (p < bound) {
        if (type != UserAgentStatement)
            break;

        // collect all user agents for this rule block
        bool has_wildcard = false;
        while (type == UserAgentStatement) {
            auto arg = GetArgument(&p, bound);
            if (strcmp((const char *)arg.get(), "*") == 0) {
                has_wildcard = true;
            }
            NextLine(&p, bound);
            type = GetStatement(&p, bound, sitemap);
        }

        // collect directives for this rule block
        while (type == AllowStatement || type == DisallowStatement || type == CrawlDelayStatement) {
            if (has_wildcard) {
                // only add directives if this rule applies to us
                if (type == AllowStatement || type == DisallowStatement) {
                    AddDirective(type, &p, bound);
                } else {
                    AddCrawlDelay(&p, bound);
                }
            } else {
                // skip the argument
                auto arg = GetArgument(&p, bound);
                (void)arg;
            }
            NextLine(&p, bound);
            type = GetStatement(&p, bound, sitemap);
        }

        // skip blank lines / invalid lines between rule blocks
        while (p < bound && type == InvalidStatement) {
            NextLine(&p, bound);
            if (p < bound)
                type = GetStatement(&p, bound, sitemap);
        }
    }
}

Directive *RobotsTxt::FindDirective(const Utf8 *path) {
    // Check the user and path against the rules in this robots.txt.  Return
    // the highest priority directive if one is found.
    //
    // Optionally report the containing rule and the highest value
    // crawl delay found among all the applicable rules.

    // 1. URL decode the path.
    // 2. Iterate over the rules, looking for one that best applies.

    // TODO: YOUR CODE HERE.
    auto decoded = UrlDecode(path);
    int i = 0;
    for (const auto &d : directives) {
        if (d && d->Match(decoded.get())) {
            return d.get();
        }
    }
    return nullptr;
}

bool RobotsTxt::UrlAllowed(const Utf8 *url) {
    // Check a full URL against the rules in this robots.txt.
    // Return true if user is allowed to crawl the URL.
    // Optionally report any crawl delay.

    // Wrapper for PathAllowed that parses the URL first.

    ParsedUrl parsedurl(url, strlen(reinterpret_cast<const char *>(url)));
    return PathAllowed(reinterpret_cast<const Utf8 *>(parsedurl.path.data()));
}

bool RobotsTxt::PathAllowed(const Utf8 *path) {
    // Check the path portion of a URL against the rules in this
    // robots.txt.  Return true if user is allowed to crawl the path.
    // Optionally report any crawl delay. Skip over any initial /
    // in the path.
    //
    // Acts as wrapper for FindDirective to avoid making the definition
    // of a Directive part of the public interface in RobotsTxt.h.

    auto d = FindDirective(*path == '/' ? path + 1 : path);
    return !d || d->type == AllowStatement;
}

Self::vector<Self::string> RobotsTxt::Sitemap() { return sitemap; }