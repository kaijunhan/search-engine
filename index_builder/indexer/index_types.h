#pragma once

#include "GenericHashBlob.h"
#include "VectorLib.h"
#include "types.h"
#include <cstdint>

struct Post {
    uint32_t delta; // NOTE: use uint32_t for smaller size -> might overflow if word is rare
};

/**
Represents a token and all its associated data
*/
class PostingList {
  public:
    struct DiskHeader {
        uint32_t posting_list_size; // size in bytes of this posting list
        uint32_t num_doc_occurrences;
        uint32_t num_skip_nodes;
        uint32_t num_posts;
    };

    struct Index {
        struct SkipNode {
            uint32_t word_location;
            uint32_t offset; // byte offset for post array
        };
        Self::vector<SkipNode> skip_nodes; // sorted array of skip nodes? Binary search
    } index;

    /**
     * EFFECT: specifies how large this posting list is
     */
    static size_t PostingListBytesRequired(const PostingList &pl);

    /**
     * EFFECT: writes representation of this posting list to buffer
     * PostingList Disk Layout
     * struct DiskHeader {
     *   uint32_t num_doc_occurrences;
     *   DocumentNumber prev_doc;
     *   uint32_t num_skip_nodes;
     *   uint32_t num_posts;
     *  }
     *  list of skipnodes
     *  list of posts
     */
    static char *WritePostingList(char *buffer, char *bufferEnd, const PostingList &pl);

    /**
     * EFFECT: add a new post and track newly seen docs
     */
    void insertPost(WordPosition pos, DocumentNumber curr_doc);

    PostingList() : num_doc_occurrences(0), prev_doc(0), index(), posts() {};

  private:
    uint32_t num_doc_occurrences;
    DocumentNumber prev_doc;  // only needed for counting, don't write to memory
    Self::vector<Post> posts; // ptr to start of all posts
};

struct DictionaryDiskHeader {
    std::size_t num_tokens;
    std::size_t num_unique_tokens;
};

inline const Self::ValueSerializer<PostingList>
    PostingListSerializer(PostingList::PostingListBytesRequired, PostingList::WritePostingList);
