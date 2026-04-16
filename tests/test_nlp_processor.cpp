// test_lemmatizer.cpp
// Two comprehensive tests for the english-specialized Lemmatizer.
//
// Build: g++ -std=c++17 -O2 -g test_lemmatizer.cpp -o test_lemmatizer
// Run:   ./test_lemmatizer
//
// On failure, the first failing CHECK aborts with a line number and message.

#include "lemmatizer.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// ------------------------------------------------------------------
// tiny check macro; prints the failing expression + context and aborts
// ------------------------------------------------------------------
#define CHECK(cond, ...) do {                                   \
    if (!(cond)) {                                              \
        std::fprintf(stderr,                                    \
            "FAIL  %s:%d  %s\n    ", __FILE__, __LINE__, #cond);\
        std::fprintf(stderr, __VA_ARGS__);                      \
        std::fprintf(stderr, "\n");                             \
        std::abort();                                           \
    }                                                           \
} while (0)

// ==================================================================
// TEST 1: public-API correctness + file-format parsing
// ==================================================================
// This covers: normal hits, misses, edge inputs, the michmech file
// format (CRLF, blank lines, malformed lines), duplicate-key semantics,
// and the contract that a miss returns the *same bytes* the caller
// passed in (not a lowercased or otherwise transformed copy).
static void test_correctness_and_parsing() {
    // A deliberately messy buffer exercising every parser quirk at once:
    //   * CRLF line endings (mixed with LF)
    //   * a blank line
    //   * a line with no TAB (malformed, must be skipped silently)
    //   * a line with empty lemma (skip)
    //   * duplicate tokens (last-wins)
    //   * many tokens sharing one lemma (interning opportunity)
    //   * a variety of word lengths
    //   * UTF-8 bytes (outside the normal ASCII contract, but the parser
    //     should pass them through as raw bytes without corrupting them)
    std::string buf;
    buf += "run\trunning\r\n";           // CRLF
    buf += "run\tran\n";                 // LF
    buf += "run\truns\r\n";
    buf += "\r\n";                       // blank line
    buf += "good\tbetter\n";
    buf += "good\tbest\n";
    buf += "mouse\tmice\n";
    buf += "child\tchildren\n";
    buf += "be\tis\n";
    buf += "be\tare\n";
    buf += "be\twas\n";
    buf += "no_tab_here_malformed\n";    // malformed: no TAB, skip
    buf += "\ttokenonly\n";              // empty lemma, skip
    buf += "lemma\t\n";                  // empty token, skip
    buf += "a\ti\n";                     // 1-char lemma and token
    buf += "pneumonoultramicroscopicsilicovolcanoconiosis\t"
           "pneumonoultramicroscopicsilicovolcanoconioses\n";  // long
    buf += "cafe\tcaf\xc3\xa9\n";        // UTF-8 "café" as a raw byte token
    buf += "run\tran\n";                 // duplicate of an earlier line
    buf += "JOG\tjogging\n";             // dup of "jog" with a different
    buf += "jog\tjogging\n";             // casing -- last write wins

    Lemmatizer lem;
    lem.load_from_buffer(buf);

    // ---- hits on normal entries ----
    struct Pair { const char* token; const char* lemma; };
    const Pair hits[] = {
        {"running", "run"},   {"ran", "run"},   {"runs", "run"},
        {"better",  "good"},  {"best", "good"},
        {"mice",    "mouse"}, {"children", "child"},
        {"is", "be"}, {"are", "be"}, {"was", "be"},
        {"i", "a"},   // 1-char
        {"pneumonoultramicroscopicsilicovolcanoconioses",
         "pneumonoultramicroscopicsilicovolcanoconiosis"},  // long
        {"caf\xc3\xa9", "cafe"},  // UTF-8 passes through as bytes
    };
    for (const auto& p : hits) {
        auto got = lem.lemmatize(p.token);
        CHECK(got == p.lemma,
              "lemmatize(\"%s\") = \"%.*s\", expected \"%s\"",
              p.token, (int)got.size(), got.data(), p.lemma);
    }

    // ---- duplicate-key semantics: last write wins ----
    // "jogging" appears twice: first as lemma "JOG", then as "jog".
    // The later insert must overwrite.
    auto jog = lem.lemmatize("jogging");
    CHECK(jog == "jog",
          "duplicate-key last-wins violated: got \"%.*s\"",
          (int)jog.size(), jog.data());

    // ---- misses: input must come back UNCHANGED (same bytes) ----
    // The contract says garbage input is returned as-is. We check both
    // the value and that it's genuinely the caller's buffer on a miss.
    const char* garbage[] = {
        "",                  // empty
        "xyzzy",             // random
        "qqqqqqqq",          // unlikely collider
        "running\x01",       // hit-prefix + junk byte
        "\xff\xfe\xfd",      // non-ASCII garbage
        "no_tab_here_malformed",  // was in input as malformed line
    };
    for (const char* g : garbage) {
        std::string_view sv{g};
        auto got = lem.lemmatize(sv);
        CHECK(got == sv,
              "miss didn't return input unchanged: in=\"%s\" out=\"%.*s\"",
              g, (int)got.size(), got.data());
        // On a miss the returned view must point at the caller's buffer,
        // not the arena -- otherwise the guarantee breaks on empty input.
        if (!sv.empty()) {
            CHECK(got.data() == sv.data(),
                  "miss returned view into arena instead of input for \"%s\"",
                  g);
        }
    }

    // ---- malformed lines were skipped, not silently inserted ----
    CHECK(lem.lemmatize("tokenonly").data() == std::string_view("tokenonly").data()
          || lem.lemmatize("tokenonly") == "tokenonly",
          "malformed line leaked into table");

    // ---- basic size sanity ----
    // We inserted 15 well-formed unique token keys (10 + 1 long + 1 utf8
    // + "i" + "jogging" dedupes to 1). The duplicate "run\tran" updates
    // rather than adds. Malformed lines don't count.
    //
    // We just check the count is in the expected ballpark rather than
    // pinning it exactly -- the parser's skip decisions for edge cases
    // aren't part of the public contract.
    CHECK(lem.size() >= 12 && lem.size() <= 16,
          "unexpected size after load: %zu", lem.size());

    std::printf("test_correctness_and_parsing: OK  (size=%zu)\n", lem.size());
}

// ==================================================================
// TEST 2: invariants + randomized stress
// ==================================================================
// This test verifies two things that unit tests usually miss:
//
//   (a) Lemma interning actually dedupes. The whole memory argument rests
//       on this. If a refactor accidentally breaks interning, the table
//       will still *work* -- just use 60% more memory. We check by asking
//       two different tokens for the same lemma and verifying the returned
//       string_views point to the *same bytes* in the arena.
//
//   (b) At realistic scale (~40K random inserts, sized to the English
//       file's capacity) every insert is retrievable, no matter how many
//       robin-hood shuffles happened, and misses never falsely hit.
//       Cross-checked against std::unordered_map as the oracle.
static void test_invariants_and_stress() {
    // ---- (a) interning invariant ----
    {
        Lemmatizer lem;
        lem.load_from_buffer(
            "run\trunning\n"
            "run\tran\n"
            "run\truns\n"
            "walk\twalking\n"
            "walk\twalked\n"
        );

        auto a = lem.lemmatize("running");
        auto b = lem.lemmatize("ran");
        auto c = lem.lemmatize("runs");
        CHECK(a == "run" && b == "run" && c == "run", "lookup values wrong");

        // Three tokens, one lemma: all three string_views must point to the
        // exact same bytes in the arena (same .data() pointer), not just
        // bytes that happen to be equal.
        CHECK(a.data() == b.data() && b.data() == c.data(),
              "interning broken: \"run\" stored at %p, %p, %p",
              (void*)a.data(), (void*)b.data(), (void*)c.data());

        // Different lemmas must live at different arena offsets.
        auto w = lem.lemmatize("walking");
        CHECK(w == "walk" && w.data() != a.data(),
              "distinct lemmas unexpectedly share arena location");
    }

    // ---- (b) randomized stress against an oracle ----
    //
    // We generate ~40K unique tokens with ~10K distinct lemmas (4-way
    // sharing on average, matching english). Every token is inserted
    // into both our Lemmatizer and a std::unordered_map oracle; then we
    // query a mix of inserted tokens (must hit with the right lemma) and
    // random garbage (must miss and return the input unchanged).
    std::mt19937 rng(0xC0FFEE);
    std::uniform_int_distribution<int> letter('a', 'z');
    auto rand_str = [&](int len) {
        std::string s(len, 'a');
        for (auto& c : s) c = static_cast<char>(letter(rng));
        return s;
    };

    const int N_LEMMAS = 10'000;
    const int N_TOKENS = 40'000;

    std::vector<std::string> lemmas;
    std::unordered_set<std::string> seen_tokens;
    std::unordered_map<std::string, std::string> oracle;
    std::string buf;
    buf.reserve(N_TOKENS * 16);

    lemmas.reserve(N_LEMMAS);
    for (int i = 0; i < N_LEMMAS; ++i) lemmas.push_back(rand_str(5 + (i % 4)));

    // Generate unique tokens, each tied to a lemma.
    std::vector<std::pair<std::string, std::string>> pairs;
    pairs.reserve(N_TOKENS);
    std::uniform_int_distribution<int> pick_lemma(0, N_LEMMAS - 1);
    std::uniform_int_distribution<int> suffix_len(0, 4);

    while ((int)pairs.size() < N_TOKENS) {
        const std::string& L = lemmas[pick_lemma(rng)];
        std::string tok = L + rand_str(suffix_len(rng));
        if (!seen_tokens.insert(tok).second) continue;  // reject duplicates
        buf.append(L).push_back('\t');
        buf.append(tok).push_back('\n');
        pairs.emplace_back(tok, L);
        oracle.emplace(tok, L);
    }

    Lemmatizer lem;
    lem.load_from_buffer(buf);
    CHECK(lem.size() == pairs.size(),
          "size mismatch: lem=%zu, expected=%zu", lem.size(), pairs.size());

    // Hit path: every inserted token must return its exact lemma.
    for (const auto& [tok, lm] : pairs) {
        auto got = lem.lemmatize(tok);
        CHECK(got == lm,
              "stress hit failed: \"%s\" -> \"%.*s\", expected \"%s\"",
              tok.c_str(), (int)got.size(), got.data(), lm.c_str());
    }

    // Miss path: random strings that aren't in the table must come back
    // unchanged. This exercises the robin-hood miss shortcut at high load.
    int miss_checks = 0;
    for (int i = 0; i < 20'000; ++i) {
        std::string g = rand_str(6 + (i % 5));
        if (oracle.count(g)) continue;  // accidental hit, skip
        std::string_view sv{g};
        auto got = lem.lemmatize(sv);
        CHECK(got == sv,
              "stress miss failed: \"%s\" -> \"%.*s\"",
              g.c_str(), (int)got.size(), got.data());
        CHECK(got.data() == sv.data(),
              "stress miss returned arena view instead of input");
        ++miss_checks;
    }
    CHECK(miss_checks > 18'000,
          "suspiciously few miss checks (%d): RNG may be colliding hard",
          miss_checks);

    // Spot-check a long run of adversarial keys: tokens with a common
    // prefix that defeats shortcut comparisons in buggy equality impls.
    for (int i = 0; i < 1000; ++i) {
        std::string shared = "commonprefix" + std::to_string(i);
        // Not in the table; must miss.
        auto got = lem.lemmatize(shared);
        CHECK(got == shared, "adversarial prefix miss failed: \"%s\"", shared.c_str());
    }

    std::printf("test_invariants_and_stress: OK  "
                "(inserted=%zu, miss_checks=%d)\n",
                pairs.size(), miss_checks);
}

int main() {
    test_correctness_and_parsing();
    test_invariants_and_stress();
    std::printf("\nAll tests passed.\n");
    return 0;
}