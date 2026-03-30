#include "index_types.h"
#include <cassert>
#include <cstdint>
#include <cstring>

size_t PostingList::PostingListBytesRequired(const PostingList &pl) { 
    size_t total =  pl.bytesRequired(); 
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
    const auto prev = posts.empty() ? 0 : posts.back().delta;
    assert(pos - prev <= UINT32_MAX);
    bool first_post = posts.empty();
    posts.pushBack(Post{static_cast<uint32_t>(pos - prev)});
    if (first_post || prev_doc < curr_doc) {
        num_doc_occurrences++;
        prev_doc = curr_doc;
    }
}

void EndDocPostingList::insertDocEnd(WordPosition pos, DocumentNumber curr_doc,
                                     Self::vector<Self::string> &&title) {
    posts.pushBack(DocEndPost{pos, curr_doc, std::move(title)});
}

char *EndDocPostingList::write(char *buffer, char *end) {
    return PostingListBase::write(buffer, end);
}