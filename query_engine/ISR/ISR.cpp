#include "ISR.h"

/**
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
 */

PostView *WordPostingListView::seek(WordPosition num) { return nullptr; }

PostView *DocEndPostingListView::seek(WordPosition num) { return nullptr; }

DictionaryView::DictionaryView(const uint8_t *ptr) {
    // TODO:
}

ISR *DictionaryView::openISR(const char *token) {
    // TODO:
    return nullptr;
}

size_t DictionaryView::getNumTokens() { return 0; }