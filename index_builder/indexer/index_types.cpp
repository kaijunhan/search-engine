#include "index_types.h"
#include <cstdint>

Post *PostingList::seek(uint32_t word_location) {
    auto &nodes = index.skip_nodes;
    uint32_t start_index = 0;
    uint32_t current_loc = 0;

    // Binary search to find the largest skip node with location <= target location
    size_t left = 0, right = nodes.size();
    while (left < right) {
        size_t mid = left + (right - left) / 2;
        if (nodes[mid].word_location <= word_location) {
            left = mid + 1;
        } else {
            right = mid;
        }
    }
    size_t idx = (left == 0) ? 0 : left - 1;
    start_index = nodes[idx].offset / sizeof(Post);
    current_loc = nodes[idx].word_location;

    // From start_index add up deltas
    for (size_t i = start_index; i < posts.size(); ++i) {
        if (current_loc == word_location) {
            return &posts[i];
        }
        current_loc += posts[i].delta;
    }

    return nullptr;
}

void PostingList::write(char *buffer) {
    struct HeaderInfo {
        size_t size;
        size_t num_occurrences;
        uint32_t num_doc_occurrences;
        size_t post_offset;
    };
    auto *start = buffer;
    // leave space for header to fill in later
    buffer += sizeof(HeaderInfo);
    // fill index
    // TODO: determine how many sync points
    // fill post
    size_t post_offset = static_cast<size_t>(buffer - start); // post starts from here
    // TODO: determine how to UTF8 encode post
    // fill header
    auto ptr = reinterpret_cast<HeaderInfo *>(start);
    *ptr = {
        .size = static_cast<size_t>(buffer - start),
        .num_occurrences = posts.size(),
        .num_doc_occurrences = num_doc_occurrences,
        .post_offset = post_offset,
    };
}

void PostingList::insertPost(WordPosition pos, DocumentNumber curr_doc) {
    const auto prev = posts.empty() ? 0 : posts.back().delta;
    assert(pos - prev <= UINT32_MAX);
    posts.pushBack(Post{static_cast<uint32_t>(pos - prev)});
    if (prev_doc < curr_doc) {
        num_doc_occurrences++;
        prev_doc = curr_doc;
    }
}