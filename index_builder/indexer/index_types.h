#pragma once

#include "VectorLib.h"
#include <cstdint>

struct Post {
    uint32_t delta;
};

/**
Represents a token and all its associated data
*/
struct PostingList {
    struct Header {
        uint32_t size;
        uint32_t num_occurrences;
        uint32_t num_doc_occurrences;
    } header;
    struct Index {
        struct SkipNode {
            uint32_t word_location;
            uint32_t offset; // byte offset for post array
        };
        Self::vector<SkipNode> skip_nodes; // sorted array of skip nodes? Binary search
    } index;
    Self::vector<Post> posts; // ptr to start of all posts

    /**
     * EFFECT: writes representation of this posting list to buffer
     Disk layout:
     uint32_t size;
     uint32_t num_occurrences;
     uint32_t num_doc_occurrences;
     uint32_t post_offset; // used to init *posts
     Index stuff; // init *index to point to past post_offset
     All posts in contiguous byte sequence block;
     */
    void write(char *buffer);

     /**
     * EFFECT: returns the post at the given word location
     */
    Post *seek(uint32_t word_location);
};