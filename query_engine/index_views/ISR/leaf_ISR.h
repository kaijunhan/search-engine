#pragma once

#include "base_types.h"
#include "index_types.h"
#include "types.h"
#include "utf8.h"
#include <optional>

class WordISR : public ISR {
  public:
    WordISR(const uint8_t *buffer)
        : curr_word(0), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
          posts_start(nullptr), posts_end(nullptr) {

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
        next_post = posts_start;
        curr_word.pos += ReadUtf8(&next_post, posts_end);
    }

    // NOTE: getCurrent returns the last seen successful attempt for a seek or next
    // if seek or next fail, getCurrent will NOT be updated
    const WordView *getCurrent() const override { return &curr_word; }

    /**
     * EFFECT: updates curr_word to be >= <num> if possible and returns curr_word
     */
    const WordView *seek(WordPosition num) override { 
        // already at or past the target
        if (curr_word.pos >= num) {
            return &curr_word;
        }
        // reach here means we know that the current word is less than the target 

        // binary search skip nodes for the last node with word_location <= num
        if (header->num_skip_nodes > 0) {
            uint32_t lo = 0, hi = header->num_skip_nodes;
            while (lo < hi) {
                uint32_t mid = lo + (hi - lo) / 2;
                if (skip_nodes[mid].word_location <= num) { 
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            // lo is the first skip node with word_location > num
            // lo - 1 is the last skip node with word_location <= num
            if (lo > 0) {
                const auto &node = skip_nodes[lo - 1];
                // only jump if skip node is ahead of our current position
                if (node.word_location > curr_word.pos) {
                    curr_word.pos = node.word_location;
                    next_post = posts_start + node.offset;
                }
            }
        }

        // linear scan forward until curr_word.pos >= num
        while (curr_word.pos < num) {
            if (!next()) {
                return nullptr;
            }
        }

        return &curr_word;
    } 

    const WordView *next() override {
        if (next_post >= posts_end) {
            return nullptr;
        }
        curr_word.pos += ReadUtf8(&next_post, posts_end); // adv the ptr
        return &curr_word;
    }

    WordPosition getStartLocation() const override { return curr_word.pos; }
    WordPosition getEndLocation() const override { return curr_word.pos; }

    // std::optional<WordView> getPrev() const {
    //     if (next_post == posts_start) {
    //         return std::nullopt;
    //     }
    //     return WordView(curr_word.pos - GetUtf8(PreviousUtf8(next_post, posts_start),
    //     posts_end));
    // }

    // const WordView *prev() {
    //     if (next_post == posts_start) {
    //         return nullptr;
    //     }
    //     next_post = PreviousUtf8(next_post, posts_start);
    //     curr_word.pos -= GetUtf8(next_post, posts_end); // don't adv ptr
    //     return &curr_word;
    // }

    uint32_t getNumOccurrences() const { return header->num_doc_occurrences; }

  private:
    WordView curr_word;
    const Utf8 *next_post; // 1 past the curr post
    const PostingListDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
};

class DocEndISR : public ISR {
  public:
    DocEndISR(const uint8_t *buffer)
        : curr(0, 0), prev_post_delta(0), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
          posts_start(nullptr), posts_end(nullptr) {

        header = reinterpret_cast<const EndDocDiskHeader *>(buffer);
        buffer += sizeof(EndDocDiskHeader);

        if (header->num_skip_nodes > 0) {
            skip_nodes = reinterpret_cast<const Index::SkipNode *>(buffer);
            buffer += header->num_skip_nodes * sizeof(Index::SkipNode);
        }

        assert(header->num_posts > 0);
        posts_start = reinterpret_cast<const Utf8 *>(buffer);
        next_post = posts_start;
        curr.pos = static_cast<WordPosition>(ReadUtf8(&next_post, posts_end));
        curr.doc_num = static_cast<DocumentNumber>(ReadUtf8(&next_post, posts_end));
    }

    const DocEndView *getCurrent() const override { return &curr; }

    const DocEndView *next() override {
        if (next_post >= posts_end) {
            return nullptr;
        }
        uint32_t size = ReadUtf8(&next_post, posts_end);
        const auto *end = next_post + size;
        assert(end <= posts_end);
        prev_post_delta = next_post;
        curr.pos += ReadUtf8(&next_post, end);
        curr.doc_num = ReadUtf8(&next_post, end);
        curr.title_start = next_post;
        curr.title_end = end;
        next_post = end;
        return &curr;
    }

    // TODO: Kai pls help with this seek also, similar to the other WordISR but each post is of
    // variable length [size][delta][doc_num][<TitleWords><TitleWords><TitleWords>....]['\0']
    // <TitleWords> : [len][char[]]
    // to jump ahead, use [size] <- represents the size in bytes (and since utf8 is a byte array,
    // jump ahead that many bytes)
    // NOTE: to set prev_post_delta, after finding curr we scan back until we hit a sentinel, then
    // ReadUTF8 to adv past [size], then set as the first byte of [delta]
    const DocEndView *seek(WordPosition num) override { return nullptr; }

    WordPosition getStartLocation() const override { return curr.pos; }
    WordPosition getEndLocation() const override { return curr.pos; }

    uint32_t getCurrentDocumentLength() {
        if (curr.doc_num == 0) {
            return curr.pos;
        }
        const auto prev_delta = GetUtf8(prev_post_delta, next_post);
        return curr.pos - prev_delta - 1;
    }
    DocumentNumber getDocumentNumber() { return curr.doc_num; }
    WordPosition getDocumentStart() {
        if (curr.doc_num == 0) {
            return 0;
        }
        const auto prev_delta = GetUtf8(prev_post_delta, next_post);
        return prev_delta + 1;
    }

    uint32_t getNumDocuments() const { return header->num_posts; }

  private:
    DocEndView curr;
    const Utf8 *prev_post_delta;
    const Utf8 *next_post;
    const EndDocDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
};
