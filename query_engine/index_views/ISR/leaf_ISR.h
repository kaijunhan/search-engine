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

/**
Define interfaces here so we can have regular and anchor versions use it
*/

class WordISR : public ISR {
  public:
    virtual const WordView *getCurrent() const override = 0;
    virtual const WordView *next() override = 0;
    virtual const WordView *previous() = 0;
    virtual const WordView *seek(WordPosition num) override = 0;
    virtual const WordView *nearest(WordPosition num) = 0;
    virtual uint32_t getNumOccurrences() const = 0;
    virtual uint32_t getNumDocuments() const = 0;
    virtual ~WordISR() = default;
};

class DocEndISR : public ISR {
  public:
    virtual const DocEndView *getCurrent() const override = 0;
    virtual const DocEndView *next() override = 0;
    virtual const DocEndView *seek(WordPosition num) override = 0;
    virtual uint32_t getCurrentDocumentLength() const = 0;
    virtual DocumentNumber getDocumentNumber() const = 0;
    virtual WordPosition getDocumentStart() const = 0;
    virtual uint32_t getNumDocuments() const = 0;
    virtual ~DocEndISR() = default;
};

/**
 * Base impl classes, virtual functions call the corresponding base type (anchor or regular)
 */
template <typename PostType, typename HeaderType, typename ViewType>
class WordISRBase : public WordISR {
  public:
    WordISRBase(const uint8_t *buffer)
        : curr_view(), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
          posts_start(nullptr), posts_end(nullptr), valid(false) {
        header = reinterpret_cast<const HeaderType *>(buffer);
        posts_end = buffer + header->posting_list_size;
        buffer += sizeof(HeaderType);
        if (header->num_skip_nodes > 0) {
            skip_nodes = reinterpret_cast<const Index::SkipNode *>(buffer);
            buffer += header->num_skip_nodes * sizeof(Index::SkipNode);
        }
        // Points to start of UTF-8 Posts
        // Posts follow the header and skip nodes immediately

        posts_start = reinterpret_cast<const Utf8 *>(buffer);
        assert(posts_end == posts_start + header->posting_list_size - sizeof(HeaderType) -
                                header->num_skip_nodes * sizeof(Index::SkipNode));
    }

    const ViewType *getCurrent() const override { return valid ? &curr_view : nullptr; }

    const ViewType *next() override {
        if (!valid || next_post >= posts_end) {
            valid = false;
            return nullptr;
        }
        PostType post = PostType::readUTF8(&next_post, posts_end);
        curr_view.pos += post.delta;
        applyPost(curr_view, post);
        return &curr_view;
    }

    const ViewType *previous() override {
        if (!valid || next_post <= posts_start) {
            valid = false;
            return nullptr;
        }
        PostType post = PostType::read_prev_UTF8(&next_post, posts_start);
        curr_view.pos -= post.delta;
        applyPost(curr_view, post);
        return &curr_view;
    }

    /**
     * EFFECT: updates curr to be first occurence >= num if possible
     * otherwise returns nullptr
     */
    const ViewType *seek(WordPosition num) override {
        if (!valid) {
            loadFirstPost();
        }
        if (curr_view.pos == num) {
            return &curr_view;
        }
        // reach here means we know that the current word is less or greater than the target

        // reposition to the best starting point at or before num
        const auto *node = findSkipNode(skip_nodes, header->num_skip_nodes, num);
        if (node) {
            curr_view.pos = node->word_location;
            next_post = posts_start + node->offset;
        } else if (curr_view.pos > num) {
            // if we couldn't jump via skip nodes and we're past the target, reset to start
            loadFirstPost();
        }
        // linear scan forward
        while (curr_view.pos < num) {
            if (!next()) {
                valid = false;
                return nullptr;
            }
        }

        // every word is more than <num> so just return curr_word
        return &curr_view;
    }

    // Similar to seek but returns closest position to num, rather than next occurent >= num (used
    // in ranker for spans)
    const ViewType *nearest(WordPosition num) override {
        if (!valid) {
            loadFirstPost();
        }
        if (curr_view.pos == num) {
            return &curr_view;
        }

        const auto *node = findSkipNode(skip_nodes, header->num_skip_nodes, num);
        if (node) {
            curr_view.pos = node->word_location;
            next_post = posts_start + node->offset;
        } else if (curr_view.pos > num) {
            loadFirstPost();
        }

        ViewType left = curr_view;
        const Utf8 *left_next = next_post;

        while (curr_view.pos < num) {
            if (!next()) {
                curr_view = left;
                next_post = left_next;
                valid = true;
                return &curr_view;
            }
            if (curr_view.pos >= num) {
                WordPosition left_dist = num - left.pos;
                WordPosition right_dist = curr_view.pos - num;
                if (left_dist <= right_dist) {
                    curr_view = left;
                    next_post = left_next;
                }
                return &curr_view;
            }
            left = curr_view;
            left_next = next_post;
        }
        return &curr_view;
    }

    WordPosition getStartLocation() const override { return curr_view.pos; }
    WordPosition getEndLocation() const override { return curr_view.pos; }

  protected:
    virtual void applyPost(ViewType &view, const PostType &post) = 0;

    void loadFirstPost() {
        next_post = posts_start;
        PostType post = PostType::readUTF8(&next_post, posts_end);
        curr_view.pos = post.delta;
        applyPost(curr_view, post);
        valid = true;
    }

    ViewType curr_view;
    const Utf8 *next_post;
    const HeaderType *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
    bool valid;
};

template <typename PostType, typename HeaderType, typename ViewType>
class DocEndISRBase : public DocEndISR {
  public:
    DocEndISRBase(const uint8_t *buffer, std::size_t posting_list_size_bytes)
        : curr_view(), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
          posts_start(nullptr), posts_end(nullptr), valid(false), curr_delta(0) {
        posts_end = buffer + posting_list_size_bytes;
        header = reinterpret_cast<const HeaderType *>(buffer);
        buffer += sizeof(HeaderType);
        if (header->num_skip_nodes > 0) {
            skip_nodes = reinterpret_cast<const Index::SkipNode *>(buffer);
            buffer += header->num_skip_nodes * sizeof(Index::SkipNode);
        }
        posts_start = reinterpret_cast<const Utf8 *>(buffer);
    }

    const ViewType *getCurrent() const override { return valid ? &curr_view : nullptr; }

    const ViewType *next() override {
        if (!valid || next_post >= posts_end) {
            valid = false;
            return nullptr;
        }
        PostType post = PostType::readUTF8(&next_post, posts_end);
        curr_delta = post.delta;
        curr_view.pos += post.delta;
        curr_view.doc_num = post.doc_num;
        applyPost(curr_view, post);
        return &curr_view;
    }
    /**
     * EFFECT: updates curr to be first occurence >= num if possible
     * otherwise returns nullptr
     */
    const ViewType *seek(WordPosition num) override {
        if (!valid) {
            loadFirstPost();
        }
        if (curr_view.pos == num) {
            return &curr_view;
        }

        const auto *node = findSkipNode(skip_nodes, header->num_skip_nodes, num);
        if (node) {
            next_post = posts_start + node->offset;
            PostType post = PostType::readUTF8(&next_post, posts_end);
            curr_delta = post.delta;
            curr_view.pos = node->word_location + post.delta;
            curr_view.doc_num = post.doc_num;
            applyPost(curr_view, post);
        } else if (curr_view.pos > num) {
            loadFirstPost();
        }

        while (curr_view.pos < num) {
            if (!next()) {
                valid = false;
                return nullptr;
            }
        }
        return &curr_view;
    }

    WordPosition getStartLocation() const override { return curr_view.pos; }
    WordPosition getEndLocation() const override { return curr_view.pos; }

    uint32_t getCurrentDocumentLength() const override {
        if (curr_view.doc_num == 0) {
            return curr_view.pos;
        }
        // Does not include doc end token in count
        return curr_delta - 1;
    }
    DocumentNumber getDocumentNumber() const override { return curr_view.doc_num; }
    WordPosition getDocumentStart() const override {
        if (curr_view.doc_num == 0) {
            return curr_view.pos;
        }
        return curr_view.pos - curr_delta + 1;
    }

    uint32_t getNumDocuments() const override { return header->num_posts; }

  protected:
    virtual void applyPost(ViewType &view, const PostType &post) = 0;

    void loadFirstPost() {
        next_post = posts_start;
        PostType post = PostType::readUTF8(&next_post, posts_end);
        curr_delta = post.delta;
        curr_view.pos = post.delta;
        curr_view.doc_num = post.doc_num;
        applyPost(curr_view, post);
        valid = true;
    }

    ViewType curr_view;
    const Utf8 *next_post;
    const HeaderType *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
    bool valid;
    uint32_t curr_delta;
};

/**
The dispatched types, vtable points to one of these
*/
class RegularWordISR : public WordISRBase<Post, PostingListDiskHeader, WordView> {
  public:
    uint32_t getNumDocuments() const override { return header->num_posts; }
    uint32_t getNumOccurrences() const override { return header->num_doc_occurrences; }
    RegularWordISR(const uint8_t *buffer)
        : WordISRBase<Post, PostingListDiskHeader, WordView>(buffer) {}

  protected:
    void applyPost(WordView &, const Post &) override {
        return; // ntg more to do
    }
};

class AnchorWordISR : public WordISRBase<AnchorTextPost, AnchorTextDiskHeader, AnchorWordView> {
  public:
    uint32_t getNumOccurrences() const override {
        return 0;
    } // shouldn't be called, is here so that code compiles

    uint32_t getNumDocuments() const override {
        return 0;
    } // shouldn't be called, is here so that code compiles

    AnchorWordISR(const uint8_t *buffer)
        : WordISRBase<AnchorTextPost, AnchorTextDiskHeader, AnchorWordView>(buffer) {}

  protected:
    void applyPost(AnchorWordView &view, const AnchorTextPost &post) override {
        view.log_count = post.log_count;
    }
};

class RegularDocEndISR : public DocEndISRBase<DocEndPost, DocEndDiskHeader, DocEndView> {
  public:
    RegularDocEndISR(const uint8_t *buffer, std::size_t size)
        : DocEndISRBase<DocEndPost, DocEndDiskHeader, DocEndView>(buffer, size) {}

  protected:
    void applyPost(DocEndView &, const DocEndPost &) override { return; }
};

class AnchorDocEndISR
    : public DocEndISRBase<AnchorDocEndPost, AnchorDocEndDiskHeader, AnchorDocEndView> {
  public:
    AnchorDocEndISR(const uint8_t *buffer, std::size_t size)
        : DocEndISRBase<AnchorDocEndPost, AnchorDocEndDiskHeader, AnchorDocEndView>(buffer, size) {}

  protected:
    void applyPost(AnchorDocEndView &view, const AnchorDocEndPost &post) override {
        view.corresponding_doc_end = post.corresponding_doc_end;
    }
};