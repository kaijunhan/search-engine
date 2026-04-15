#include "types.h"
#include "utf8.h"
#include <cstdint>

#define SKIP_NODE_INTERVAL 128

struct PostingListDiskCommon {
    uint32_t posting_list_size;
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

struct PostingListDiskHeader {
    uint32_t posting_list_size; // size in bytes of this posting list
    uint32_t num_doc_occurrences;
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

struct DocEndDiskHeader {
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

struct AnchorTextDiskHeader {
    uint32_t posting_list_size;
    uint32_t num_skip_nodes;
};

// TODO: not sure what to put here
struct AnchorDocEndDiskHeader {
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

///////////////////////////////////////////////

struct DictionaryDiskHeader {
    std::size_t num_tokens;
    std::size_t num_unique_tokens;
    std::size_t doc_end_posting_list_bytes;
};

struct AnchorDictionaryDiskHeader {
    std::size_t doc_end_posting_list_bytes;
};

///////////////////////////////////////////////

struct Post {
    uint32_t delta; // NOTE: use uint32_t for smaller size -> might overflow if word is rare
    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const { return WriteUtf8(start, delta, end); }
    uint32_t bytesUTF8() const { return SizeOfUtf8(delta); }
    static Post readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        return {static_cast<uint32_t>(ReadUtf8Integer(start, end))};
    }

    static Post read_prev_UTF8(const Utf8 **start, const Utf8 *bound = nullptr) {
        const Utf8* prev = PreviousUtf8(*start, bound);
        const Utf8* tmp = prev;
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(&tmp, *start));
        *start = prev;
        return {delta};
    }
};

struct AnchorTextPost {
    uint32_t delta;
    uint8_t log_count;

    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const {
        start = WriteUtf8(start, delta, end);
        return WriteUtf8(start, log_count, end);
    }

    uint32_t bytesUTF8() const { return SizeOfUtf8(delta) + SizeOfUtf8(log_count); }

    static AnchorTextPost readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(start, end));
        uint8_t log_count = static_cast<uint8_t>(ReadUtf8Integer(start, end));
        return {delta, log_count};
    }

    static AnchorTextPost read_prev_UTF8(const Utf8 **start, const Utf8 *bound = nullptr) {
        const Utf8* log_byte = PreviousUtf8(*start, bound);
        const Utf8* delta_byte = PreviousUtf8(log_byte, bound);

        const Utf8* tmp1 = delta_byte;
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(&tmp1, *start));

        const Utf8* tmp2 = delta_byte;
        uint8_t log_count = static_cast<uint8_t>(ReadUtf8Integer(&tmp2, *start));
        
        *start = delta_byte;
        return {delta, log_count};
    }
};

struct DocEndPost {
    uint32_t delta;
    DocumentNumber doc_num;

    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const {
        start = WriteUtf8(start, delta, end);
        return WriteUtf8(start, doc_num, end);
    }

    uint32_t bytesUTF8() const { return SizeOfUtf8(delta) + SizeOfUtf8(doc_num); }

    static DocEndPost readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(start, end));
        DocumentNumber doc_num = static_cast<DocumentNumber>(ReadUtf8Integer(start, end));
        return {delta, doc_num};
    }
};

struct AnchorDocEndPost {
    uint32_t delta;
    DocumentNumber doc_num;
    WordPosition corresponding_doc_end; // word position of the original doc end

    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const {
        start = WriteUtf8(start, delta, end);
        start = WriteUtf8(start, doc_num, end);
        return WriteUtf8(start, corresponding_doc_end, end);
    }

    uint32_t bytesUTF8() const {
        return SizeOfUtf8(delta) + SizeOfUtf8(doc_num) + SizeOfUtf8(corresponding_doc_end);
    }

    static AnchorDocEndPost readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(start, end));
        DocumentNumber doc_num = static_cast<DocumentNumber>(ReadUtf8Integer(start, end));
        WordPosition corresponding_doc_end = static_cast<WordPosition>(ReadUtf8Integer(start, end));
        return {delta, doc_num, corresponding_doc_end};
    }
};

struct Index {
    struct SkipNode {
        uint32_t word_location;
        uint32_t offset; // byte offset for post array
    };
    Self::vector<SkipNode> skip_nodes; // sorted array of skip nodes? Binary search
};
