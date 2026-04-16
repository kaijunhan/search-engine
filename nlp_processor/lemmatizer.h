#pragma once

#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// size for the ~42K-pair English file with headroom. 
// Compile time so the tables are allocated once at load and never grow.
inline constexpr std::size_t ExpectedPairs      = 45000;
inline constexpr std::size_t ExpectedArenaBytes = 600000;  // ~13 B/pair
inline constexpr std::size_t MainTableCapacity  = 65536;   // 2^16, ~0.7 load
inline constexpr std::size_t InternTableCapacity = 32768;  // 2^15, ~0.5 load

// packed 32-bit reference into the arena: 24-bit offset + 8-bit length.
struct StringRef {
    std::uint32_t packed;

    static StringRef make(std::uint32_t offset, std::uint32_t length) {
        assert(offset < (1u << 24));
        assert(length < 256);
        return StringRef{(offset << 8) | (length & 0xFFu)};
    }
    std::uint32_t offset() const { return packed >> 8; }
    std::uint32_t length() const { return packed & 0xFFu; }
};
static_assert(sizeof(StringRef) == 4, "StringRef must be 4 bytes");

class Lemmatizer {
public:
    Lemmatizer() = default;

    // load the lemmatization-en.txt file. Per-line format:
    //     lemma<TAB>token<CR?><LF>
    void load_from_file(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("cannot open " + path);
        std::string contents((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
        load_from_buffer(contents);
    }

    void load_from_buffer(std::string_view buf) {
        init_tables();

        std::size_t i = 0, n = buf.size();
        while (i < n) {
            std::size_t line_start = i;
            while (i < n && buf[i] != '\n') ++i;
            std::size_t line_end = i;
            if (i < n) ++i;  // consume '\n'

            if (line_end > line_start && buf[line_end - 1] == '\r') --line_end;
            if (line_end == line_start) continue;

            std::size_t tab = line_start;
            while (tab < line_end && buf[tab] != '\t') ++tab;
            if (tab == line_end) continue;  // malformed, skip

            std::string_view lemma = buf.substr(line_start, tab - line_start);
            std::string_view token = buf.substr(tab + 1, line_end - tab - 1);
            if (lemma.empty() || token.empty()) continue;

            insert(token, lemma);
        }
    }

    // assume `word` must be lowercase ASCII; on a miss, it's
    // returned unchanged. Returns a view into the arena on a hit, or into
    // `word` on a miss -- valid as long as this Lemmatizer and `word` live.
    std::string_view lemmatize(std::string_view word) const {
        if (word.empty() || main_map.empty()) return word;

        const std::uint64_t h   = hash_bytes(word);
        const std::uint32_t mask = static_cast<std::uint32_t>(main_map.size() - 1);
        std::uint32_t idx  = static_cast<std::uint32_t>(h) & mask;
        const std::uint16_t top = top_bits(h);
        std::uint16_t dib = 0;

        // robin hood: if we hit a slot with dib < ours, our key can't be present -- it would have displaced the occupant on insert. 
        // this ensures we miss garbage input fast 
        while (true) {
            const Slot& s = main_map[idx];
            if (!s.occupied || s.dib < dib) return word;
            if (s.hash_top == top && equal_str(s.token_ref, word)) {
                return arena_view(s.lemma_ref);
            }
            idx = (idx + 1) & mask;
            ++dib;
        }
    }

    std::size_t size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }

    std::size_t memory_bytes() const noexcept {
        return arena.capacity()
             + main_map.capacity() * sizeof(Slot)
             + intern_map.capacity() * sizeof(Slot);
    }

private:
    // 12 bytes: two StringRefs (token + lemma) plus probe metadata.
    // In the intern table, only token_ref is used (it points to the lemma
    // string in the arena); lemma_ref is ignored.
    struct Slot {
        StringRef     token_ref = {0};  // 4 bytes 
        StringRef     lemma_ref = {0};  // 4 bytes
        std::uint16_t hash_top  = 0;  // top 16 bits of hash: fast reject
        std::uint8_t  dib       = 0;  // distance from ideal bucket
        std::uint8_t  occupied  = 0;
    };
    static_assert(sizeof(Slot) == 12, "Slot must be 12 bytes");

    void init_tables() {
        arena.clear();
        arena.reserve(ExpectedArenaBytes);
        main_map.assign(MainTableCapacity, Slot{});
        intern_map.assign(InternTableCapacity, Slot{});
        size_ = 0;
    }

    // add a (token -> lemma) pair - assume tables are sized by init tables
    void insert(std::string_view token, std::string_view lemma) {
        StringRef lref = intern_lemma(lemma);

        const std::uint64_t h = hash_bytes(token);
        const std::uint32_t mask = static_cast<std::uint32_t>(main_map.size() - 1);
        std::uint32_t idx = static_cast<std::uint32_t>(h) & mask;

        Slot incoming;
        incoming.token_ref = append_to_arena(token);
        incoming.lemma_ref = lref;
        incoming.hash_top  = top_bits(h);
        incoming.dib       = 0;
        incoming.occupied  = 1;

        while (true) {
            Slot& s = main_map[idx];
            if (!s.occupied) { s = incoming; ++size_; return; }
            if (s.hash_top == incoming.hash_top && equal_str(s.token_ref, token)) {
                s.lemma_ref = incoming.lemma_ref;  // duplicate key, update
                return;
            }
            if (s.dib < incoming.dib) std::swap(s, incoming);
            assert(incoming.dib < 255);  // uint8_t dib would overflow
            ++incoming.dib;
            idx = (idx + 1) & mask;
        }
    }

    // return StringRef to `s`, appending it to the arena if it's new.
    // used during load so duplicate lemmas are stored exactly once.
    StringRef intern_lemma(std::string_view s) {
        const std::uint64_t h = hash_bytes(s);
        const std::uint32_t mask = static_cast<std::uint32_t>(intern_map.size() - 1);
        std::uint32_t idx = static_cast<std::uint32_t>(h) & mask;
        const std::uint16_t top = top_bits(h);
        std::uint8_t dib = 0;

        while (true) {
            Slot& is = intern_map[idx];
            if (!is.occupied) {
                StringRef ref = append_to_arena(s);
                is.token_ref = ref;
                is.hash_top  = top;
                is.dib       = dib;
                is.occupied  = 1;
                return ref;
            }
            if (is.hash_top == top && equal_str(is.token_ref, s)) return is.token_ref;
            ++dib;
            idx = (idx + 1) & mask;
        }
    }

    StringRef append_to_arena(std::string_view s) {
        std::uint32_t off = static_cast<std::uint32_t>(arena.size());
        arena.append(s);
        return StringRef::make(off, static_cast<std::uint32_t>(s.size()));
    }

    std::string_view arena_view(StringRef r) const {
        return std::string_view{arena.data() + r.offset(), r.length()};
    }

    bool equal_str(StringRef r, std::string_view s) const {
        if (r.length() != s.size()) return false;
        return std::memcmp(arena.data() + r.offset(), s.data(), s.size()) == 0;
    }

    static std::uint16_t top_bits(std::uint64_t h) {
        return static_cast<std::uint16_t>(h >> 48);
    }

    // FNV-1a 64. Tight and fine for short ASCII keys.
    static std::uint64_t hash_bytes(std::string_view sv) noexcept {
        std::uint64_t h = 1469598103934665603ULL;
        for (unsigned char c : sv) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

    std::string        arena;  // one contiguous buffer holding every stored string (both token and lemma) guaranteed unique 
    std::vector<Slot>  main_map;   // mapping token -> lemma 
    std::vector<Slot>  intern_map;  // keeps track of the StringRef into the arena for a lemma to allow deduplication (used only during load of the dictionary)
    std::size_t        size_ = 0;

// StringRef are 32-bit packed (24-bit offset + 8-bit length) - our arena stays under 16 MB and no English word exceeds 255 bytes
// lemma dedup - many tokens share a lemma (eg. run, ran, running, runs, ...) so we intern each distinct lemma once
// The intern table reuses the same Slot layout as the main table, with the lemma_ref field unused
// flat, linear-probing robin-hood hash table: one vector<Slot>, no pointer chasing
};
