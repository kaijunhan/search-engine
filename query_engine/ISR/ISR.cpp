#include "ISR.h"
#include "GenericHashBlob.h"

/*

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

ISR *DictionaryView::openISR(const char *token) {
    // TODO:
    return nullptr;
}
    
size_t DictionaryView::getNumTokens() {
    return 0;
}

PostingListView* PostingListView::ReadPostingList(const char* token, const DictionaryView& dict) {
    const Self::GenericHashBlob *blob = dict.getBlob();
    if (!blob)
        return nullptr;

    const Self::GenericSerialTuple *tuple = blob->Find(token);
    if (!tuple)
        return nullptr;

    const char *buffer = tuple->ValueDataPtr();

    // Initialize a WordPostingListView with zero-copy pointers
    PostingListView *view = new PostingListView();

    // Read Header
    std::memcpy(&view->header, buffer, sizeof(PostingList::DiskHeader));
    buffer += sizeof(PostingList::DiskHeader);

    // Points to SkipNodes
    if (view->header.num_skip_nodes > 0) {
        view->skip_nodes = reinterpret_cast<const PostingList::Index::SkipNode *>(buffer);
        buffer += view->header.num_skip_nodes * sizeof(PostingList::Index::SkipNode);
    }

    // Points to start of UTF-8 Posts
    // Posts follow the header and skip nodes immediately
    if (view->header.num_posts > 0) {
        view->posts_start = reinterpret_cast<const Utf8 *>(buffer);
    }

    return view;
}