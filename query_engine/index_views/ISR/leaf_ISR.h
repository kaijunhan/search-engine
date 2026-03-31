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
     * EFFECT: updates curr_word to be == <num> if possible and returns curr_word. otherwise it
     * returns the closest match if exact word position does not exist (closest match is defined as
     * the smallest delta between <num> and curr_word)
     */
    const WordView *seek(WordPosition num) override {
        if (curr_word.pos == num) {
            return &curr_word;
        }
        // reach here means we know that the current word is less or greater than the target

        // reposition to the best starting point at or before num
        bool jumped = false;
        if (header->num_skip_nodes > 0) {
            // binary search for the last skip node with word_location <= num
            uint32_t lo = 0, hi = header->num_skip_nodes;
            while (lo < hi) {
                uint32_t mid = lo + (hi - lo) / 2;
                if (skip_nodes[mid].word_location <= num)
                    lo = mid + 1;
                else
                    hi = mid;
            }
            if (lo > 0) {
                // there is at least one skip node where it is more than target
                const auto &node = skip_nodes[lo - 1];
                curr_word.pos = node.word_location;
                next_post = posts_start + node.offset;
                jumped = true;
            }
            // if lo is equal to zero, then that means every skip node is more than <num> and cannot
            // be an exact match
        }

        // if we couldn't jump via skip nodes and we're past the target, reset to start
        if (!jumped && curr_word.pos > num) {
            next_post = posts_start;
            curr_word.pos = 0;
            curr_word.pos += ReadUtf8(&next_post, posts_end);
        }

        // linear scan forward, tracking position before num to find closest match
        while (curr_word.pos < num) {
            WordPosition prev_pos = curr_word.pos;
            const Utf8 *saved_next = next_post;
            if (!next()) {
                // end of list, curr_word (< num) is the closest we have
                return &curr_word;
            }
            if (curr_word.pos == num) {
                return &curr_word;
            }
            if (curr_word.pos > num) {
                // reach here means ensured that prev_pos < num < curr_word.pos
                // return whichever is closer
                if (num - prev_pos <= curr_word.pos - num) {
                    curr_word.pos = prev_pos;
                    next_post = saved_next;
                }
                return &curr_word;
            }
        }

        // every word is more than <num> so just return curr_word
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

        header = reinterpret_cast<const DocEndDiskHeader *>(buffer);
        buffer += sizeof(DocEndDiskHeader);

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
    /**
     * EFFECT: updates curr to be == <num> if possible and returns curr.
     * otherwise returns the closest match (smallest delta between <num> and curr.pos)
     *
     * Post layout: [size][delta][doc_num][<TitleWords><TitleWords><TitleWords>....]['\0']
     * <TitleWords> : [len][char[]] Skip node offset points to [size] of the post at that skip node.
     */
    const DocEndView *seek(WordPosition num) override {
        if (curr.pos == num) {
            return &curr;
        }

        // reposition to the best starting point at or before num
        bool jumped = false;
        if (header->num_skip_nodes > 0) {
            uint32_t lo = 0, hi = header->num_skip_nodes;
            while (lo < hi) {
                uint32_t mid = lo + (hi - lo) / 2;
                if (skip_nodes[mid].word_location <= num)
                    lo = mid + 1;
                else
                    hi = mid;
            }
            if (lo > 0) {
                const auto &node = skip_nodes[lo - 1];
                // skip node offset points to [size] of this post
                const Utf8 *p = posts_start + node.offset;
                uint32_t size = ReadUtf8(&p, posts_end);
                const auto *post_end = p + size;

                prev_post_delta = p;    // points to [delta]
                ReadUtf8(&p, post_end); // skip [delta] — use skip node's absolute position instead
                curr.pos = node.word_location;
                curr.doc_num = ReadUtf8(&p, post_end);
                curr.title_start = p;
                curr.title_end = post_end;
                next_post = post_end;
                jumped = true;
            }
        }

        // if we couldn't jump via skip nodes and we're past the target, reset to start
        if (!jumped && curr.pos > num) {
            next_post = posts_start;
            // first post: [size][delta][doc_num][titles][sentinel]
            uint32_t size = ReadUtf8(&next_post, posts_end);
            const auto *post_end = next_post + size;
            prev_post_delta = next_post;
            curr.pos = static_cast<WordPosition>(
                ReadUtf8(&next_post, post_end)); // read pos then advance pointer
            curr.doc_num = static_cast<DocumentNumber>(
                ReadUtf8(&next_post, post_end)); // read doc num then advance pointer
            curr.title_start = next_post;
            curr.title_end = post_end;
            next_post = post_end;
        }

        // linear scan forward - tracking position before num to find closest match
        while (curr.pos < num) {
            WordPosition prev_pos = curr.pos;
            const Utf8 *saved_next = next_post;
            const Utf8 *saved_prev_delta = prev_post_delta;
            DocumentNumber saved_doc_num = curr.doc_num;
            const Utf8 *saved_title_start = curr.title_start;
            const Utf8 *saved_title_end = curr.title_end;
            if (!next()) { // no more nodes left
                return &curr;
            }
            if (curr.pos == num) { // return exact match
                return &curr;
            }
            if (curr.pos > num) { // return the closest match
                if (num - prev_pos <= curr.pos - num) {
                    curr.pos = prev_pos;
                    curr.doc_num = saved_doc_num;
                    curr.title_start = saved_title_start;
                    curr.title_end = saved_title_end;
                    next_post = saved_next;
                    prev_post_delta = saved_prev_delta;
                }
                return &curr;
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
    const DocEndDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
};
