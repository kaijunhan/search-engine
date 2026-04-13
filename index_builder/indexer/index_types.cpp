#include "index_types.h"
#include "types.h"
#include <cassert>
#include <cstdint>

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

void AnchorDocEndPostingList::insertDocEnd(WordPosition pos, DocumentNumber curr_doc,
                                           WordPosition corresponding_doc_end) {
    const WordPosition delta = has_prev ? (pos - prev_pos) : pos;
    assert(delta <= UINT32_MAX);
    posts.emplaceBack(delta, curr_doc, corresponding_doc_end);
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
    // note: we serialize here and not use ptrs since PostingList may or may not be aligned?
    PostingListDiskHeader header;
    std::memcpy(&header, buffer, sizeof(PostingListDiskHeader));

    pl.num_doc_occurrences = header.num_doc_occurrences;

    const char *ptr = buffer + sizeof(PostingListDiskHeader);

    // Skip nodes are used for seeking, here we can ignore the whole list of nodes
    if (header.num_skip_nodes > 0) {
        ptr += header.num_skip_nodes * sizeof(Index::SkipNode);
    }

    const Utf8 *utf8_ptr = reinterpret_cast<const Utf8 *>(ptr);
    for (uint32_t i = 0; i < header.num_posts; ++i) {
        pl.posts.pushBack(Post::readUTF8(&utf8_ptr));
    }
    return pl;
}