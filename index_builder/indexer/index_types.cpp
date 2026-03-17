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

#include <cassert>
#include <cstring>

// Maintain disk header to store all the sizes
struct DiskHeader {
    uint32_t num_doc_occurrences;
    DocumentNumber prev_doc;
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

size_t PostingList::PostingListBytesRequired(const PostingList &pl) {
    size_t total = sizeof(DiskHeader);
    total += pl.index.skip_nodes.size() * sizeof(Index::SkipNode);
    total += pl.posts.size() * sizeof(Post);
    return total;
}

char *PostingList::WritePostingList(char *buffer, char *bufferEnd, const PostingList &pl) {
    // ensure we allocated a buffer of appropriate size
    size_t needed = PostingListBytesRequired(pl);
    assert(buffer + needed <= bufferEnd);

    DiskHeader header;
    header.num_doc_occurrences = pl.num_doc_occurrences;
    header.prev_doc = pl.prev_doc;
    header.num_skip_nodes = static_cast<uint32_t>(pl.index.skip_nodes.size());
    header.num_posts = static_cast<uint32_t>(pl.posts.size());

    // copy the header into buffer
    std::memcpy(buffer, &header, sizeof(DiskHeader));
    buffer += sizeof(DiskHeader);

    // copy the skip nodes
    size_t skipNodesBytes = header.num_skip_nodes * sizeof(Index::SkipNode);
    if (skipNodesBytes > 0) {
        std::memcpy(buffer, pl.index.skip_nodes.data(), skipNodesBytes);
    }
    buffer += skipNodesBytes;

    // copy all the posts
    size_t postsBytes = header.num_posts * sizeof(Post);
    if (postsBytes > 0) {
        std::memcpy(buffer, pl.posts.data(), postsBytes);
    }
    buffer += postsBytes;

    return buffer;
}

// copy the raw bytes into a PostingList object (should we just read directly from the hashblob instead?)
PostingList PostingList::ReadPostingList(const char *buffer) {
    PostingList pl;
    
    // copy the header into p1
    DiskHeader header;
    std::memcpy(&header, buffer, sizeof(DiskHeader));
    buffer += sizeof(DiskHeader);

    pl.num_doc_occurrences = header.num_doc_occurrences;
    pl.prev_doc = header.prev_doc;

    // copy skip nodes into p1 by pushing back into the vector
    if (header.num_skip_nodes > 0) {
        pl.index.skip_nodes.reserve(header.num_skip_nodes);
        const auto *skipNodesPtr = reinterpret_cast<const Index::SkipNode *>(buffer);
        for (uint32_t i = 0; i < header.num_skip_nodes; ++i) {
            pl.index.skip_nodes.pushBack(skipNodesPtr[i]);
        }
        buffer += header.num_skip_nodes * sizeof(Index::SkipNode);
    }

    // copy each post into the posts vector 
    if (header.num_posts > 0) {
        pl.posts.reserve(header.num_posts);
        const auto *postsPtr = reinterpret_cast<const Post *>(buffer);
        for (uint32_t i = 0; i < header.num_posts; ++i) {
            pl.posts.pushBack(postsPtr[i]);
        }
        buffer += header.num_posts * sizeof(Post);
    }

    return pl; // return the PostingList that we just created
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