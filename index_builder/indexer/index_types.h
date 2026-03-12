#pragma once

#include <cstdint>

enum class TokenType : char {
    Url = '#',
    Title = '@',
    Anchor_Text = '$',
    End_Of_Doc = '%',
};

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
        // TODO: need to define some data storage + algorithm
    } *index;
    Post *posts; // ptr to start of all posts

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
};
