#pragma once

#include "base_types.h"
#include "index_types.h"
#include "types.h"
#include "utf8.h"

// TODO: Add ISRs for anchor text

template <typename SkipNodeT>
const SkipNodeT *findSkipNode(const SkipNodeT *skip_nodes, uint32_t count, WordPosition num) {
    if (!skip_nodes || count == 0) {
        return nullptr;
    }
    // binary search for the last skip node with word_location <= num
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (skip_nodes[mid].word_location <= num)
            lo = mid + 1;
        else
            hi = mid;
    }

    // if lo is equal to zero, then every skip node has every location > num
    if (lo == 0) {
        return nullptr;
    }

    return &skip_nodes[lo - 1];
}

class WordISR : public ISR {
  public:
    WordISR(const uint8_t *buffer)
        : curr_word(0), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
          posts_start(nullptr), posts_end(nullptr), valid(false) {

        header = reinterpret_cast<const PostingListDiskHeader *>(buffer);
        buffer += sizeof(PostingListDiskHeader);

        // Points to SkipNodes
        if (header->num_skip_nodes > 0) {
            skip_nodes = reinterpret_cast<const Index::SkipNode *>(buffer);
            buffer += header->num_skip_nodes * sizeof(Index::SkipNode);
        }
        // Points to start of UTF-8 Posts
        // Posts follow the header and skip nodes immediately
        assert(header->num_posts > 0); // we can assume posting lists are non-empty

        posts_start = reinterpret_cast<const Utf8 *>(buffer);
        posts_end = posts_start + header->posting_list_size;
    }

    const WordView *getCurrent() const override {
        if (!valid) {
            return nullptr;
        }
        return &curr_word;
    }

    /**
     * EFFECT: updates curr to be first occurence >= num if possible
     * otherwise returns nullptr
     */
    const WordView *seek(WordPosition num) override {
        if (!valid) {
            loadFirstPost();
        }
        if (curr_word.pos == num) {
            return &curr_word;
        }
        // reach here means we know that the current word is less or greater than the target

        // reposition to the best starting point at or before num
        const auto *node = findSkipNode(skip_nodes, header->num_skip_nodes, num);
        if (node) {
            curr_word.pos = node->word_location;
            next_post = posts_start + node->offset;
        } else {
            // if we couldn't jump via skip nodes and we're past the target, reset to start
            if (curr_word.pos > num) {
                loadFirstPost();
            }
        }

        // linear scan forward
        while (curr_word.pos < num) {
            if (!next()) {
                valid = false;
                return nullptr;
            }
        }

        // every word is more than <num> so just return curr_word
        return &curr_word;
    }

    // Similar to seek but returns closest position to num, rather than next occurent >= num (used
    // in ranker for spans)
    const WordView *nearest(WordPosition num) {
        if (!valid) {
            loadFirstPost();
        }
        if (curr_word.pos == num) {
            return &curr_word;
        }
        // reach here means we know that the current word is less or greater than the target

        // reposition to the best starting point at or before num
        const auto *node = findSkipNode(skip_nodes, header->num_skip_nodes, num);
        if (node) {
            curr_word.pos = node->word_location;
            next_post = posts_start + node->offset;
        } else {
            // if we couldn't jump via skip nodes and we're past the target, reset to start
            if (curr_word.pos > num) {
                loadFirstPost();
            }
        }

        WordView left_word = curr_word;
        const Utf8 *left_next_post = next_post;

        // linear scan forward, finding closest match to num on either side
        while (curr_word.pos < num) {
            if (!next()) {
                curr_word = left_word;
                next_post = left_next_post;
                valid = true;
                return &curr_word;
            }

            if (curr_word.pos >= num) {
                WordPosition left_dist = num - left_word.pos;
                WordPosition right_dist = curr_word.pos - num;

                if (left_dist <= right_dist) {
                    curr_word = left_word;
                    next_post = left_next_post;
                }
                return &curr_word;
            }

            left_word = curr_word;
            left_next_post = next_post;
        }

        // every word is more than <num> so just return curr_word
        return &curr_word;
    }

    const WordView *next() override {
        if (!valid || next_post >= posts_end) {
            valid = false;
            return nullptr;
        }
        curr_word.pos += ReadUtf8Integer(&next_post, posts_end); // adv the ptr
        return &curr_word;
    }

    // const WordView *prev() override {
    //     if (!valid || next_post >= posts_end) {
    //         valid = false;
    //         return nullptr;
    //     }
    //     curr_word.pos += ReadUtf8Integer(&next_post, posts_end); // adv the ptr
    //     return &curr_word;
    // }

    WordPosition getStartLocation() const override { return curr_word.pos; }
    WordPosition getEndLocation() const override { return curr_word.pos; }
    uint32_t getNumOccurrences() const { return header->num_doc_occurrences; }

  private:
    WordView curr_word;
    const Utf8 *next_post; // 1 past the curr post
    const PostingListDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
    bool valid;

    void loadFirstPost() {
        next_post = posts_start;
        curr_word.pos = ReadUtf8Integer(&next_post, posts_end);
        valid = true;
    }
};

class DocEndISR : public ISR {
  public:
    DocEndISR(const uint8_t *buffer, std::size_t posting_list_size_bytes)
        : curr(0, 0), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
          posts_start(nullptr), posts_end(nullptr), valid(false), curr_delta(0) {

        posts_end = buffer + posting_list_size_bytes;
        header = reinterpret_cast<const DocEndDiskHeader *>(buffer);
        buffer += sizeof(DocEndDiskHeader);

        if (header->num_skip_nodes > 0) {
            skip_nodes = reinterpret_cast<const Index::SkipNode *>(buffer);
            buffer += header->num_skip_nodes * sizeof(Index::SkipNode);
        }

        assert(header->num_posts > 0);
        posts_start = reinterpret_cast<const Utf8 *>(buffer);
    }

    const DocEndView *getCurrent() const override {
        if (!valid) {
            return nullptr;
        }
        return &curr;
    }

    const DocEndView *next() override {
        if (!valid || next_post >= posts_end) {
            valid = false;
            return nullptr;
        }
        curr_delta = ReadUtf8Integer(&next_post, posts_end);
        curr.pos += curr_delta;
        curr.doc_num = ReadUtf8Integer(&next_post, posts_end);
        return &curr;
    }

    // Kai pls help with this seek also, similar to the other WordISR but each post is of
    // variable length [size][delta][doc_num][<TitleWords><TitleWords><TitleWords>....]['\0']
    // <TitleWords> : [len][char[]]
    // to jump ahead, use [size] <- represents the size in bytes (and since utf8 is a byte array,
    // jump ahead that many bytes)
    // NOTE: to set prev_post_delta, after finding curr we scan back until we hit a sentinel, then
    // ReadUTF8 to adv past [size], then set as the first byte of [delta]
    /**
     * EFFECT: updates curr to be first occurence >= num if possible
     * otherwise returns nullptr
     *
     * Post layout: [size][delta][doc_num][<TitleWords><TitleWords><TitleWords>....]['\0']
     * <TitleWords> : [len][char[]] Skip node offset points to [size] of the post at that skip node.
     */
    const DocEndView *seek(WordPosition num) override {
        if (!valid) {
            loadFirstPost();
        }
        if (curr.pos == num) {
            return &curr;
        }

        // reposition to the best starting point at or before num
        const auto *node = findSkipNode(skip_nodes, header->num_skip_nodes, num);
        if (node) {
            // skip node offset points to [size] of this post
            next_post = posts_start + node->offset;
            curr_delta = ReadUtf8Integer(
                &next_post, posts_end); // skip [delta] — use skip node's absolute position instead
            curr.pos = node->word_location;
            curr.doc_num = ReadUtf8Integer(&next_post, posts_end);
        } else {
            // if we couldn't jump via skip nodes and we're past the target, reset to start
            if (curr.pos > num) {
                loadFirstPost();
            }
        }

        // linear scan forward
        while (curr.pos < num) {
            if (!next()) {
                valid = false;
                return nullptr;
            }
        }
        return &curr;
    }

    WordPosition getStartLocation() const override { return curr.pos; }
    WordPosition getEndLocation() const override { return curr.pos; }

    uint32_t getCurrentDocumentLength() {
        if (curr.doc_num == 0) {
            return curr.pos;
        }
        // Does not include doc end token in count
        return curr_delta - 1;
    }
    DocumentNumber getDocumentNumber() { return curr.doc_num; }
    WordPosition getDocumentStart() {
        if (curr.doc_num == 0) {
            return curr.pos;
        }
        return curr.pos - curr_delta + 1;
    }

    uint32_t getNumDocuments() const { return header->num_posts; }

  private:
    DocEndView curr;
    const Utf8 *next_post;
    const DocEndDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
    bool valid;
    uint32_t curr_delta;

    void loadFirstPost() {
        next_post = posts_start;
        // first post: [delta][doc_num]
        curr_delta = static_cast<WordPosition>(
            ReadUtf8Integer(&next_post, posts_end)); // read pos then advance pointer
        curr.pos = curr_delta;
        curr.doc_num = static_cast<DocumentNumber>(
            ReadUtf8Integer(&next_post, posts_end)); // read doc num then advance pointer
        valid = true;
    }
};

/**
For anchor text posting list
*/
class AnchorWordIST : public ISR {};