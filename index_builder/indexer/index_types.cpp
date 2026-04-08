#include "index_types.h"
#include "types.h"
#include <cassert>
#include <cstdint>
#include <cstring>

size_t PostingList::PostingListBytesRequired(const PostingList &pl) {
    size_t total = pl.bytesRequired();
    pl.cached_posting_list_size = pl.cached_post_bytes;
    return total;
}

char *PostingList::WritePostingList(char *buffer, char *bufferEnd, const PostingList &pl) {
    // ensure we allocated a buffer of appropriate size
    size_t needed = PostingListBytesRequired(pl);
    assert(buffer + needed <= bufferEnd);
    return pl.write(buffer, bufferEnd);
}

void PostingList::insertPost(WordPosition pos, DocumentNumber curr_doc) {
    bool first_post = posts.empty();
    const WordPosition delta = has_prev ? (pos - prev_pos) : pos;
    assert(delta <= UINT32_MAX);
    posts.pushBack(Post{delta});
    prev_pos = pos;
    has_prev = true;

    if (first_post || prev_doc < curr_doc) {
        num_doc_occurrences++;
        prev_doc = curr_doc;
    }
}

void DocEndPostingList::insertDocEnd(WordPosition pos, DocumentNumber curr_doc) {
    const WordPosition delta = has_prev ? (pos - prev_pos) : pos;
    assert(delta <= UINT32_MAX);
    posts.emplaceBack(delta, curr_doc);
    prev_pos = pos;
    has_prev = true;
}

void AnchorTextPostingList::insertPost(WordPosition pos, uint8_t freq) {
    const WordPosition delta = has_prev ? (pos - prev_pos) : pos;
    assert(delta <= UINT32_MAX);
    posts.emplaceBack(delta, freq);
    prev_pos = pos;
    has_prev = true;
}

PostingList PostingList::ReadPostingList(const char *buffer) {
    PostingList pl;
    const auto *header = reinterpret_cast<const PostingListDiskHeader *>(buffer);
    pl.num_doc_occurrences = header->num_doc_occurrences;
    pl.cached_posting_list_size = header->posting_list_size;

    const char *ptr = buffer + sizeof(PostingListDiskHeader);

    // Skip nodes — they are used for seeking, but here we read the whole list
    if (header->num_skip_nodes > 0) {
        ptr += header->num_skip_nodes * sizeof(Index::SkipNode);
    }

    const Utf8 *utf8_ptr = reinterpret_cast<const Utf8 *>(ptr);
    for (uint32_t i = 0; i < header->num_posts; ++i) {
        pl.posts.pushBack(Post::readUTF8(&utf8_ptr));
    }
    return pl;
}