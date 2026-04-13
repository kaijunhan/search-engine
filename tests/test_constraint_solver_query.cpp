#include "ConstraintSolver.h"
#include "HtmlParser.h"
#include "Node.h"
#include "QueryCompiler.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "index_types.h"
#include "index_views.h"
#include "indexer.h"
#include "link_data.h"
#include "link_payload.h"
#include "parsed_html_data.h"
#include "ranker.h"
#include "smart_ptr.h"
#include "types.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

// ─── Per-document bookkeeping ────────────────────────────────────────────

struct DocumentInfo {
    std::string url;
    std::unordered_set<std::string> word_set; // unique words (title + body) for membership test
    std::vector<std::string> word_sequence;   // ordered words (title then body) for phrase test
};

// ─── Fetch HTML from a URL via curl ──────────────────────────────────────

static std::string fetchHTML(const std::string &url) {
    // Sanitize: only allow URLs that look reasonable
    if (url.empty() || url.find('\'') != std::string::npos) {
        return {};
    }

    std::string cmd = "curl -sL --max-time 15 '";
    cmd += url;
    cmd += "' 2>/dev/null";

    FILE *pipe = popen(cmd.c_str(), "r");
    if (!pipe)
        return {};

    std::string result;
    char buf[8192];
    while (size_t n = fread(buf, 1, sizeof(buf), pipe)) {
        result.append(buf, n);
    }
    pclose(pipe);
    return result;
}

// ─── Recursive query evaluator against a DocumentInfo ────────────────────
//
// Walks the AST produced by QueryCompiler and decides whether a document
// *should* match the query based on its word set / sequence.

static bool evaluateNode(const Node *node, const DocumentInfo &doc);

static bool evaluateSearchWord(const SearchWord *sw, const DocumentInfo &doc) {
    std::string word(sw->text.cstr(), sw->text.size());
    return doc.word_set.count(word) > 0;
}

static bool evaluatePhrase(const Phrase *ph, const DocumentInfo &doc) {
    // Collect phrase words
    std::vector<std::string> phrase_words;
    for (const Node *n = ph->left; n; n = n->next) {
        const auto *sw = dynamic_cast<const SearchWord *>(n);
        if (!sw)
            return false;
        phrase_words.emplace_back(sw->text.cstr(), sw->text.size());
    }
    if (phrase_words.empty())
        return false;
    if (phrase_words.size() == 1) {
        return doc.word_set.count(phrase_words[0]) > 0;
    }

    // Slide over the document word sequence looking for an exact match
    if (doc.word_sequence.size() < phrase_words.size())
        return false;
    for (size_t i = 0; i <= doc.word_sequence.size() - phrase_words.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < phrase_words.size(); ++j) {
            if (doc.word_sequence[i + j] != phrase_words[j]) {
                match = false;
                break;
            }
        }
        if (match)
            return true;
    }
    return false;
}

static bool evaluateNestedConstraint(const NestedConstraint *nc, const DocumentInfo &doc) {
    return evaluateNode(nc->content, doc);
}

static bool evaluateSimpleConstraint(const SimpleConstraint *sc, const DocumentInfo &doc) {
    bool result = evaluateNode(sc->content, doc);
    if (sc->type == NotType || sc->type == MinusType) {
        return !result;
    }
    return result;
}

// BaseConstraint = AND of SimpleConstraints
static bool evaluateBaseConstraint(const BaseConstraint *bc, const DocumentInfo &doc) {
    for (const Node *n = bc->left; n; n = n->next) {
        const auto *sc = dynamic_cast<const SimpleConstraint *>(n);
        if (!sc) {
            if (!evaluateNode(n, doc))
                return false;
            continue;
        }
        if (!evaluateSimpleConstraint(sc, doc))
            return false;
    }
    return true;
}

// Constraint = OR of BaseConstraints
static bool evaluateConstraint(const Constraint *c, const DocumentInfo &doc) {
    for (const Node *n = c->left; n; n = n->next) {
        const auto *bc = dynamic_cast<const BaseConstraint *>(n);
        if (bc) {
            if (evaluateBaseConstraint(bc, doc))
                return true;
        } else {
            if (evaluateNode(n, doc))
                return true;
        }
    }
    return false;
}

// Generic dispatcher
static bool evaluateNode(const Node *node, const DocumentInfo &doc) {
    if (!node)
        return false;

    if (const auto *c = dynamic_cast<const Constraint *>(node))
        return evaluateConstraint(c, doc);
    if (const auto *bc = dynamic_cast<const BaseConstraint *>(node))
        return evaluateBaseConstraint(bc, doc);
    if (const auto *sc = dynamic_cast<const SimpleConstraint *>(node))
        return evaluateSimpleConstraint(sc, doc);
    if (const auto *ph = dynamic_cast<const Phrase *>(node))
        return evaluatePhrase(ph, doc);
    if (const auto *nc = dynamic_cast<const NestedConstraint *>(node))
        return evaluateNestedConstraint(nc, doc);
    if (const auto *sw = dynamic_cast<const SearchWord *>(node))
        return evaluateSearchWord(sw, doc);

    return false;
}

// Evaluate a query string against a document
static bool queryMatchesDocument(const Self::string &query, const DocumentInfo &doc) {
    Self::UniquePtr<Constraint> ast = QueryCompiler::compileAST(query);
    if (!ast)
        return false;
    return evaluateConstraint(ast.get(), doc);
}

// ─── Build a ParsedHTMLData from an HtmlParser + URL ─────────────────────

static ParsedHTMLData buildParsedHTMLData(const Self::string &url, HtmlParser &&parser) {
    ParsedHTMLData phd{
        .data = StoredLink{PostCrawlData{1, false, false}, url},
        .parsed_html_owned = std::move(parser),
        .gzip_size = static_cast<uint32_t>(parser.original_html_size),
    };
    return phd;
}

// ─── main ────────────────────────────────────────────────────────────────

int main(int argc, char **argv) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <url_file> <query_file>\n";
        return 1;
    }

    const std::string url_file_path = argv[1];
    const std::string query_file_path = argv[2];

    // ── 1. Read URLs ─────────────────────────────────────────────────────
    std::vector<std::string> urls;
    {
        std::ifstream uf(url_file_path);
        if (!uf.is_open()) {
            std::cerr << "Cannot open URL file: " << url_file_path << "\n";
            return 1;
        }
        std::string line;
        while (std::getline(uf, line)) {
            // trim whitespace
            while (!line.empty() &&
                   (line.back() == '\r' || line.back() == ' ' || line.back() == '\n'))
                line.pop_back();
            if (line.empty())
                continue;
            // Ensure https://
            if (line.rfind("https://", 0) != 0) {
                std::cerr << "Skipping non-https URL: " << line << "\n";
                continue;
            }
            if (line.size() > MAX_URL_LENGTH_ALLOWED) {
                std::cerr << "Skipping too-long URL: " << line << "\n";
                continue;
            }
            urls.push_back(line);
        }
    }

    if (urls.empty()) {
        std::cerr << "No valid URLs found in " << url_file_path << "\n";
        return 1;
    }
    std::cout << "Loaded " << urls.size() << " URLs.\n";

    // ── 2. Fetch and parse HTML ──────────────────────────────────────────
    std::vector<DocumentInfo> documents;
    // Keep serialized buffers alive until after index build
    std::vector<std::vector<char>> serialized_buffers;

    IndexChunkWriter writer(static_cast<uint32_t>(urls.size()));

    for (size_t i = 0; i < urls.size(); ++i) {
        std::cout << "Fetching [" << (i + 1) << "/" << urls.size() << "] " << urls[i] << " ... ";
        std::cout.flush();

        std::string html = fetchHTML(urls[i]);
        if (html.empty()) {
            std::cout << "SKIP (empty response)\n";
            continue;
        }

        Self::string html_self(html.c_str(), html.size());
        HtmlParser parser(html_self, 0 /* min_words – accept any valid page */);
        if (!parser.valid) {
            std::cout << "SKIP (invalid HTML)\n";
            continue;
        }

        // Build document info for verification
        DocumentInfo doc;
        doc.url = urls[i];
        for (size_t w = 0; w < parser.titleWords.size(); ++w) {
            std::string word(parser.titleWords[w].cstr(), parser.titleWords[w].size());
            doc.word_set.insert(word);
            doc.word_sequence.push_back(word);
        }
        for (size_t w = 0; w < parser.words.size(); ++w) {
            std::string word(parser.words[w].cstr(), parser.words[w].size());
            doc.word_set.insert(word);
            doc.word_sequence.push_back(word);
        }

        // Build ParsedHTMLData, serialize, deserialize as view, and insert into index
        Self::string url_self(urls[i].c_str(), urls[i].size());
        ParsedHTMLData phd = buildParsedHTMLData(url_self, std::move(parser));

        uint32_t enc_size = phd.encodingSize();
        std::vector<char> buf(enc_size + 64); // small padding for safety
        uint32_t written = phd.write(buf.data(), buf.data() + buf.size());
        assert(written == enc_size);

        ParsedHTMLDataView view = ParsedHTMLDataView::read(buf.data(), buf.data() + written);

        // Create IndexedLink with basic static ranking data
        IndexedLink indexed_link;
        memset(&indexed_link.data, 0, sizeof(StaticRankingData));
        indexed_link.data.packed.set_dist_from_seed(1);
        indexed_link.data.title_length =
            static_cast<uint8_t>(std::min<size_t>(view.titleWords.size(), 255));
        indexed_link.data.desc_length =
            static_cast<uint8_t>(std::min<size_t>(view.words.size(), 255));
        indexed_link.link = url_self;

        writer.insert(view, std::move(indexed_link));

        // Keep buffer alive (not strictly needed since insert copies, but safe)
        serialized_buffers.push_back(std::move(buf));

        documents.push_back(std::move(doc));
    }

    if (documents.empty()) {
        std::cerr << "No documents successfully parsed.\n";
        return 1;
    }
    std::cout << "\nSuccessfully indexed " << documents.size() << " documents.\n";

    // ── 3. Write index to temp directory ─────────────────────────────────
    std::string index_dir = "/tmp/test_constraint_solver_" + std::to_string(getpid());
    fs::create_directories(index_dir);

    // ConstraintSolver/IndexChunkView expect a chunk directory path ending with '/'.
    std::string index_dir_with_sep = index_dir;
    if (index_dir_with_sep.empty() || index_dir_with_sep.back() != '/') {
        index_dir_with_sep.push_back('/');
    }

    Self::string index_dir_self(index_dir_with_sep.c_str(), index_dir_with_sep.size());
    writer.write(index_dir_self);
    std::cout << "Index written to " << index_dir << "\n\n";

    // Free serialized buffers now
    serialized_buffers.clear();

    // ── 4. Read queries ──────────────────────────────────────────────────
    std::vector<std::string> queries;
    {
        std::ifstream qf(query_file_path);
        if (!qf.is_open()) {
            std::cerr << "Cannot open query file: " << query_file_path << "\n";
            fs::remove_all(index_dir);
            return 1;
        }
        std::string line;
        while (std::getline(qf, line)) {
            while (!line.empty() &&
                   (line.back() == '\r' || line.back() == ' ' || line.back() == '\n'))
                line.pop_back();
            if (!line.empty())
                queries.push_back(line);
        }
    }

    if (queries.empty()) {
        std::cerr << "No queries found in " << query_file_path << "\n";
        fs::remove_all(index_dir);
        return 1;
    }
    std::cout << "Loaded " << queries.size() << " queries.\n\n";

    // ── 5. Run each query through ConstraintSolver and verify ────────────
    int total_tests = 0;
    int passed_tests = 0;
    int failed_tests = 0;

    for (size_t qi = 0; qi < queries.size(); ++qi) {
        const auto &query_str = queries[qi];
        Self::string query_self(query_str.c_str(), query_str.size());

        std::cout << "═══════════════════════════════════════════════════════\n";
        std::cout << "Query [" << (qi + 1) << "/" << queries.size() << "]: \"" << query_str
                  << "\"\n";
        std::cout << "───────────────────────────────────────────────────────\n";

        // ── 5a. Determine expected matches from parsed HTML ──────────
        std::unordered_set<std::string> expected_urls;
        auto normalize_url = [](const std::string &url) -> std::string {
            if (url.rfind("https://", 0) == 0)
                return url;
            return "https://" + url;
        };
        for (const auto &doc : documents) {
            if (queryMatchesDocument(query_self, doc)) {
                expected_urls.insert(normalize_url(doc.url));
            }
        }

        std::cout << "  Expected matching documents: " << expected_urls.size() << " / "
                  << documents.size() << "\n";

        // ── 5b. Run ConstraintSolver ─────────────────────────────────
        auto ranker = Self::SharedPtr<QueryRanker>::make(
            query_self, 1 /* one chunk */, 1 /* one ranker thread */,
            static_cast<uint16_t>(documents.size() + 10));
        {
            ConstraintSolver solver(query_self, index_dir_self, ranker);
            std::cout << "  Solver found: " << solver.getLocalMatchCount() << " matches in "
                      << solver.getTime() << " ms\n";
        }

        ranker->start_timer();
        auto results = ranker->get_results();

        // Collect returned URLs

        std::unordered_set<std::string> returned_urls;
        std::vector<std::string> returned_urls_vec;
        for (size_t r = 0; r < results.size(); ++r) {
            std::string url(results[r]->url.data(), results[r]->url.size());
            std::string norm_url = normalize_url(url);
            returned_urls.insert(norm_url);
            returned_urls_vec.push_back(norm_url);
        }

        std::cout << "  Solver returned: " << returned_urls.size() << " documents\n";
        if (!returned_urls_vec.empty()) {
            std::cout << "    Documents found:" << std::endl;
            for (const auto &url : returned_urls_vec) {
                std::cout << "      " << url << std::endl;
            }
        }

        // ── 5c. Verify: check for false positives ────────────────────
        bool query_passed = true;

        for (const auto &url : returned_urls) {
            total_tests++;
            if (expected_urls.count(url) == 0) {
                std::cerr << "  FAIL (false positive): solver returned \"" << url
                          << "\" but query should NOT match this document" << "\n";
                failed_tests++;
                query_passed = false;
            } else {
                passed_tests++;
            }
        }

        // ── 5d. Verify: check for false negatives ────────────────────
        for (const auto &url : expected_urls) {
            total_tests++;
            if (returned_urls.count(url) == 0) {
                std::cerr << "  FAIL (false negative): document \"" << url
                          << "\" should match query but was NOT returned" << "\n";
                failed_tests++;
                query_passed = false;
            } else {
                passed_tests++;
            }
        }

        if (query_passed) {
            std::cout << "  PASSED" << "\n";
        }
        std::cout << "\n";
    }

    // ── 6. Summary ───────────────────────────────────────────────────────
    std::cout << "═══════════════════════════════════════════════════════\n";
    std::cout << "RESULTS: " << passed_tests << " passed, " << failed_tests << " failed out of "
              << total_tests << " checks\n";

    // Cleanup
    fs::remove_all(index_dir);

    if (failed_tests > 0) {
        std::cerr << "SOME TESTS FAILED" << "\n";
        return 1;
    }

    std::cout << "ALL TESTS PASSED" << "\n";
    return 0;
}
