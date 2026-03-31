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

// #pragma GCC optimize("O2")

#include "Robots.h"
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>

using namespace std;

//
// Utilities
//

class ParsedUrl {
  private:
    Utf8 *pathBuffer;

  public:
    const Utf8 *CompleteUrl;
    Utf8 *Service, *Host, *Port, *Path;

    ParsedUrl(const Utf8 *url) {
        // Assumes url points to static text but
        // does not check.

        CompleteUrl = url;

        pathBuffer = new Utf8[strlen((const char *)url) + 1];
        const Utf8 *f;
        Utf8 *t;
        for (t = pathBuffer, f = url; *t++ = *f++;)
            ;

        Service = pathBuffer;

        const Utf8 Colon = ':', Slash = '/';
        Utf8 *p;
        for (p = pathBuffer; *p && *p != Colon; p++)
            ;

        if (*p) {
            // Mark the end of the Service.
            *p++ = 0;

            if (*p == Slash)
                p++;
            if (*p == Slash)
                p++;

            Host = p;

            for (; *p && *p != Slash && *p != Colon; p++)
                ;

            if (*p == Colon) {
                // Port specified.  Skip over the colon and
                // the port number.
                *p++ = 0;
                Port = p;
                for (; *p && *p != Slash; p++)
                    ;
            } else
                Port = p;

            if (*p)
                // Mark the end of the Host and Port.
                *p++ = 0;

            // Whatever remains is the Path.
            Path = p;
        } else
            Host = Path = p;
    }

    ~ParsedUrl() { delete[] pathBuffer; }
};

int HexLiteralCharacter(char c) {
    // If c contains the Ascii code for a hex character, return the
    // binary value; otherwise, -1.

    int i;

    if ('0' <= c && c <= '9')
        i = c - '0';
    else if ('a' <= c && c <= 'f')
        i = c - 'a' + 10;
    else if ('A' <= c && c <= 'F')
        i = c - 'A' + 10;
    else
        i = -1;

    return i;
}

Utf8 *UrlDecode(const Utf8 *path) {
    // Unencode any %xx encodings of characters in the path but
    // this variation leaves %2f "/" encodings unchanged.

    // (Unencoding can only shorten a string or leave it unchanged.
    // It never gets longer.)

    // Caller responsibility to delete [ ] the returned string.

    Utf8 *decode = new Utf8[strlen((const char *)path) + 1], *t = decode, c, d;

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

[[gnu::always_inline]]
Utf8 *GetArgument(const Utf8 **start, const Utf8 *bound) {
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

    Utf8 *result = new Utf8[len + 1]; //* allocate on heap
    for (auto i = 0; i < len; ++i) {
        result[i] = begin[i];
    }
    result[len] = '\0';

    *start = s;
    return result;
}

[[gnu::always_inline]]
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

//
// Statement parsing and evaluation
//

[[gnu::always_inline]]
StatementType GetStatement(const Utf8 **start, const Utf8 *bound, vector<string> &sitemap) {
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
            Utf8 *arg = GetArgument(start, bound);
            sitemap.push_back(string((char *)arg));
            delete[] arg;
            NextLine(start, bound);
        } else if (type == InvalidStatement) {
            NextLine(start, bound);
        } else {
            return type;
        }
    }

    return InvalidStatement;
}

class Wildcard {
  private:
    bool Match(const Utf8 *wildcard, const Utf8 *path) {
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

  public:
    Utf8 *wildcard; // URL-decoded version of the argument
    size_t length, literalBytes;
    bool endsInDollarSign;

    Wildcard(const Utf8 **start, const Utf8 *bound) {
        // Create a wildcard using the argument immediately
        // following in the input stream.
        //
        // 1. Get the argument.
        // 2. Discard any initial / and create a URL-decoded version.
        // 3. Count how many literal bytes there are.
        // 4. Note the length and whether it ends in $.
        // 5. Discard the original version as no longer needed.

        // YOUR CODE HERE. done
        Utf8 *arg = GetArgument(start, bound); // 1 get arg
        if (!arg) {
            wildcard = nullptr;
            length = literalBytes = 0;
            endsInDollarSign = false;
            return;
        }

        // 2 discard /, create url decoded version
        Utf8 *p = arg;
        if (*p == '/') {
            ++p;
        }

        wildcard = UrlDecode(p);

        // 3. Count how many literal bytes there are.
        length = strlen((const char *)wildcard);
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

        // 5. Discard the original version as no longer needed.
        delete[] arg;
    }

    ~Wildcard() { delete[] wildcard; }

    bool Match(const Utf8 *path) { return Match(wildcard, path); }
};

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

class Directive {
  public:
    StatementType type;
    Wildcard wildcard;

    Directive *Match(const Utf8 *path) { return wildcard.Match(path) ? this : nullptr; }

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

    Directive(const StatementType type, const Utf8 **start, const Utf8 *bound)
        : type(type), wildcard(start, bound) {}

    ~Directive() {}
};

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

    //* YOUR CODE HERE. done
    Directive *d = new Directive(type, start, bound);
    // create directive with new bc it stays on heap

    auto it = directives.begin();
    for (; it != directives.end(); ++it) {
        if (TakesPriority(d, *it)) {
            break;
        }
    }

    directives.insert(it, d);
}

void RobotsTxt::AddCrawlDelay(const Utf8 **start, const Utf8 *bound) {
    // A Crawl-delay statement has been found.  Read the argument
    // and attempt to convert to aninteger with atoi( ).  If it's
    // larger than current delay, use the new value.

    //  YOUR CODE HERE. done
    Utf8 *arg = GetArgument(start, bound);
    if (!arg)
        return;

    int delay = atoi((const char *)arg);
    delete[] arg;

    if (delay > crawlDelay) { // comes from rule
        crawlDelay = delay;
    }
}

// Constructor to parse the robots.txt file contents into a
// set of rules and sitemaps.

RobotsTxt::RobotsTxt(const Utf8 *robotsTxt, const size_t length) {
    // Read the file one line at a time until the end, parsing
    // it into a vector of rules.

    const Utf8 *p = robotsTxt, *bound = p + length;
    StatementType type = InvalidStatement;

    // Skip over any byte order mark.

    if (strncmp((const char *)Utf8BOMString, (const char *)p, sizeof(Utf8BOMString)) == 0)
        p += sizeof(Utf8BOMString);

    // Skip over everything until a User-agent: is found.

    while (p < bound && (type = GetStatement(&p, bound, sitemap)) != UserAgentStatement)
        p = NextLine(&p, bound);

    // 1. Create a new rule.
    // 2. Collect the user agents.
    // 3. Collect the directives.
    // 4. Add this rule to the list.

    // YOUR CODE HERE.
    cout << "ENTERING SECOND WHILE USER AGENT" << endl;
    bool found = false;
    while (type == UserAgentStatement || !found) {
        auto arg = GetArgument(&p, bound);
        if (strcmp((const char *)arg, "*") == 0) {
            found = true;
        }
        p = NextLine(&p, bound);
        type = GetStatement(&p, bound, sitemap);
    }

    // once we reach here we are definitely not on user agent statement and we have found *
    // user agent

    cout << "ENTERING THIRD WHILE USER AGENT" << endl;
    while (type == AllowStatement || type == DisallowStatement || type == CrawlDelayStatement) {
        if (type == AllowStatement || type == DisallowStatement) {
            AddDirective(type, &p, bound);
        } else {
            AddCrawlDelay(&p, bound);
        }

        p = NextLine(&p, bound);
        type = GetStatement(&p, bound, sitemap);
    }
}

RobotsTxt::~RobotsTxt() {
    // Delete the Directives.
    for (auto d : directives)
        delete d;

    // The sitemap vector will clean up itself.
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
    Utf8 *decoded = UrlDecode(path);
    Directive *bestDirective = nullptr;

    for (const auto &d : directives) {
        if (d && d->Match(decoded)) {
            return d; // return the first match
        }
    }

    delete[] decoded;

    return bestDirective;
}

bool RobotsTxt::UrlAllowed(const Utf8 *url) {
    // Check a full URL against the rules in this robots.txt.
    // Return true if user is allowed to crawl the URL.
    // Optionally report any crawl delay.

    // Wrapper for PathAllowed that parses the URL first.

    ParsedUrl parsedurl(url);
    return PathAllowed(parsedurl.Path);
}

bool RobotsTxt::PathAllowed(const Utf8 *path) {
    // Check the path portion of a URL against the rules in this
    // robots.txt.  Return true if user is allowed to crawl the path.
    // Optionally report any crawl delay. Skip over any initial /
    // in the path.
    //
    // Acts as wrapper for FindDirective to avoid making the definition
    // of a Directive part of the public interface in RobotsTxt.h.

    Directive *d = FindDirective(*path == '/' ? path + 1 : path);
    return !d || d->type == AllowStatement;
}

vector<string> RobotsTxt::Sitemap() { return sitemap; }