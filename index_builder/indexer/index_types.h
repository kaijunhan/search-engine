#pragma once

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
    /**
     * EFFECT: writes representation of this posting list to buffer
     Disk layout:
     size_t size;
     size_t num_occurrences;
     uint32_t num_doc_occurrences;
     size_t post_offset; // used to init *posts
     Index stuff; // init *index to point to past post_offset
     All posts in contiguous byte sequence block;
     */
    void write(char *buffer);

    /**
     * EFFECT: returns the post at the given word location
     */
    Post *seek(uint32_t word_location);

    /**
     * EFFECT: add a new post and track newly seen docs
     */
    void insertPost(WordPosition pos, DocumentNumber curr_doc);

    PostingList() : num_doc_occurrences(0), prev_doc(0), index(), posts() {};

  private:
    uint32_t num_doc_occurrences;
    DocumentNumber prev_doc;
    struct Index {
        struct SkipNode {
            uint32_t word_location;
            uint32_t offset; // byte offset for post array
        };
        Self::vector<SkipNode> skip_nodes; // sorted array of skip nodes? Binary search
    } index;
    Self::vector<Post> posts; // ptr to start of all posts
};