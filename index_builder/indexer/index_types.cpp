#include "index_types.h"
#include "utf8.h"
#include <cassert>
#include <cstdint>
#include <cstring>



// Maintain disk header to store all the sizes
#if 0
struct DiskHeader {
    uint32_t num_doc_occurrences;
    DocumentNumber prev_doc;
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};
#endif

size_t PostingList::PostingListBytesRequired(const PostingList &pl) {
    size_t total = sizeof(PostingList::DiskHeader);
    total += pl.index.skip_nodes.size() * sizeof(Index::SkipNode);
    for (size_t i = 0; i < pl.posts.size(); ++i) {
        total += SizeOfUtf8(pl.posts[i].delta);
    }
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

    // copy all the posts using UTF-8 encoding
    Utf8 *utf8_buffer = reinterpret_cast<Utf8 *>(buffer);
    Utf8 *utf8_buffer_end = reinterpret_cast<Utf8 *>(bufferEnd);
    for (size_t i = 0; i < pl.posts.size(); ++i) {
        utf8_buffer = WriteUtf8(utf8_buffer, pl.posts[i].delta, utf8_buffer_end);
    }
    buffer = reinterpret_cast<char *>(utf8_buffer);

    return buffer;
}


void PostingList::insertPost(WordPosition pos, DocumentNumber curr_doc) {
    const auto prev = posts.empty() ? 0 : posts.back().delta;
    assert(pos - prev <= UINT32_MAX);
    bool first_post = posts.empty();
    posts.pushBack(Post{static_cast<uint32_t>(pos - prev)});
    if (first_post || prev_doc < curr_doc) {
        num_doc_occurrences++;
        prev_doc = curr_doc;
    }
}