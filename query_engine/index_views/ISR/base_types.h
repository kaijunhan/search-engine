#pragma once

#include "index_types.h"
#include "types.h"
#include "utf8.h"
#include <cassert>
#include <optional>

class PostView {
  public:
    virtual WordPosition getStartLocation() const = 0;
    virtual WordPosition getEndLocation() const = 0;
};

class WordView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    WordView(WordPosition n) : pos(n) {}

  private:
    friend class PostingListView;
    WordPosition pos;
};

class PhraseView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos_start; }
    WordPosition getEndLocation() const override { return pos_end; }
    PhraseView(uint32_t start, uint32_t end) : pos_start(start), pos_end(end) {}

  private:
    friend class PhraseISR;
    WordPosition pos_start;
    WordPosition pos_end;
};

class DocEndView : public PostView {
  public:
    WordPosition getStartLocation() const override { return pos; }
    WordPosition getEndLocation() const override { return pos; }
    DocumentNumber getDocNum() const { return doc_num; }
    DocEndView(WordPosition p, DocumentNumber d) : pos(p), doc_num(d) {}

  private:
    friend class EndDocPostingListView;
    WordPosition pos;
    DocumentNumber doc_num;
};

/**
Class to represent a view over a PostingList
ISRs will operate on this obj
*/
class PostingListView {
  public:
    /**
     * EFFECT: updates curr_word to be >= <num> if possible and returns curr_word
     */
    const WordView *seek(WordPosition num) const { return nullptr; } // TODO: Kai

    // NOTE: getCurrent returns the last seen successful attempt for a seek or next
    // if seek or next fail, getCurrent will NOT be updated
    const WordView *getCurrent() const { return &curr_word; }

    std::optional<WordView> getPrev() const {
        if (next_post == posts_start) {
            return std::nullopt;
        }
        return WordView(curr_word.pos - GetUtf8(PreviousUtf8(next_post, posts_start), posts_end));
    }

    const WordView *prev() {
        if (next_post == posts_start) {
            return nullptr;
        }
        next_post = PreviousUtf8(next_post, posts_start);
        curr_word.pos -= GetUtf8(next_post, posts_end); // don't adv ptr
        return &curr_word;
    }

    const WordView *next() {
        if (next_post >= posts_end) {
            return nullptr;
        }
        curr_word.pos += ReadUtf8(&next_post, posts_end); // adv the ptr
        return &curr_word;
    }

    PostingListView(const uint8_t *buffer)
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

    const PostingListDiskHeader *getHeaderInfo() const { return header; }

  private:
    WordView curr_word;
    const Utf8 *next_post; // 1 past the curr post

    // Zero-copy view members
    const PostingListDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
};

class EndDocPostingListView {
  public:
    // TODO: Kai pls help with this seek also, same as the other one but adv by 2 utf reads per post
    const DocEndView *seek(WordPosition num) { return nullptr; }

    const DocEndView *getCurrent() const { return &curr; }

    const DocEndView *next() {
        if (next_post >= posts_end) {
            return nullptr;
        }
        curr.pos += ReadUtf8(&next_post, posts_end);
        curr.doc_num = static_cast<DocumentNumber>(ReadUtf8(&next_post, posts_end));
        return &curr;
    }

    const DocEndView *prev() {
        if (next_post == posts_start) {
            return nullptr;
        }
        next_post = PreviousUtf8(next_post, posts_start);
        curr.doc_num = GetUtf8(next_post, posts_end); // don't adv ptr
        next_post = PreviousUtf8(next_post, posts_start);
        curr.pos -= GetUtf8(next_post, posts_end); // don't adv ptr
        return &curr;
    }

    std::optional<DocEndView> getPrev() const {
        if (next_post == posts_start) {
            return std::nullopt;
        }
        auto tmp = PreviousUtf8(next_post, posts_start);
        const auto doc_num = static_cast<DocumentNumber>(GetUtf8(tmp, posts_end));
        return DocEndView(curr.pos - GetUtf8(PreviousUtf8(tmp, posts_start), posts_end), doc_num);
    }

    EndDocPostingListView(const uint8_t *buffer)
        : curr(0, 0), next_post(nullptr), header(nullptr), skip_nodes(nullptr),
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

    const EndDocDiskHeader *getHeaderInfo() const { return header; }

  private:
    DocEndView curr;
    const Utf8 *next_post;

    const EndDocDiskHeader *header;
    const Index::SkipNode *skip_nodes;
    const Utf8 *posts_start;
    const Utf8 *posts_end;
};

// ISR for each token has to be able to report its current location and attributes, and needs a
// next() and seek() function. We also want a getStartNumber() and getEndNumber() function to
// know the range of word numbers that this ISR covers
class ISR {
  public:
    virtual const PostView *getCurrent() const = 0;
    virtual const PostView *next() = 0;
    virtual const PostView *seek(WordPosition num) = 0;
    virtual WordPosition getStartLocation() const = 0;
    virtual WordPosition getEndLocation() const = 0;
    virtual ~ISR() = default;
};
