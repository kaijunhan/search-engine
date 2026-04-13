#pragma once

#include "GenericHashBlob.h"
#include "VectorLib.h"
#include "types.h"
#include "utf8.h"
#include <concepts>
#include <cstdint>
#include <cstring>

#define SKIP_NODE_INTERVAL 128

//////////// regular posting list types //////////////

struct PostingListDiskHeader {
    uint32_t posting_list_size; // size in bytes of this posting list
    uint32_t num_doc_occurrences;
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

struct Post {
    uint32_t delta; // NOTE: use uint32_t for smaller size -> might overflow if word is rare
    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const { return WriteUtf8(start, delta, end); }
    uint32_t bytesUTF8() const { return SizeOfUtf8(delta); }
    static Post readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        return {static_cast<uint32_t>(ReadUtf8Integer(start, end))};
    }
};

//////////// doc end posting list types //////////////

struct DocEndDiskHeader {
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

struct DocEndPost {
    uint32_t delta;
    DocumentNumber doc_num;

    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const {
        start = WriteUtf8(start, delta, end);
        return WriteUtf8(start, doc_num, end);
    }

    uint32_t bytesUTF8() const { return SizeOfUtf8(delta) + SizeOfUtf8(doc_num); }

    static DocEndPost readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(start, end));
        DocumentNumber doc_num = static_cast<DocumentNumber>(ReadUtf8Integer(start, end));
        return {delta, doc_num};
    }
};

//////////// anchor text posting list types /////////////

struct AnchorTextDiskHeader {
    uint32_t num_skip_nodes;
};

struct AnchorTextPost {
    uint32_t delta;
    uint8_t log_count;

    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const {
        start = WriteUtf8(start, delta, end);
        return WriteUtf8(start, log_count, end);
    }

    uint32_t bytesUTF8() const { return SizeOfUtf8(delta) + SizeOfUtf8(log_count); }

    static AnchorTextPost readUTF8(const Utf8 **start, const Utf8 *end = nullptr) {
        uint32_t delta = static_cast<uint32_t>(ReadUtf8Integer(start, end));
        uint8_t log_count = static_cast<uint8_t>(ReadUtf8Integer(start, end));
        return {delta, log_count};
    }
};

//////////// shared types //////////////////

template <typename T>
concept PostConcept = requires(T t, Utf8 *start, Utf8 *end) {
    { t.writeUTF8(start, end) } -> std::same_as<Utf8 *>;
    { t.bytesUTF8() } -> std::same_as<uint32_t>;
};

struct Index {
    struct SkipNode {
        uint32_t word_location;
        uint32_t offset; // byte offset for post array
    };
    Self::vector<SkipNode> skip_nodes; // sorted array of skip nodes? Binary search
};

template <PostConcept PostType, typename Derived>
class PostingListBase {
  public:
    size_t bytesRequired() const {
        assert(index.skip_nodes.size() == 0);

        cached_post_bytes = 0;

        for (size_t i = 0; i < posts.size(); ++i) {
            cached_post_bytes += posts[i].bytesUTF8();
        }

        uint32_t num_skip_nodes = (posts.size() > 0) ? (posts.size() - 1) / SKIP_NODE_INTERVAL : 0;

        auto header = static_cast<const Derived *>(this)->makeHeader();
        header.num_skip_nodes = num_skip_nodes;
        size_t total = sizeof(header);
        total += num_skip_nodes * sizeof(Index::SkipNode);
        total += cached_post_bytes;
        return total;
    }

    void populateSkipNodes() const {
        // index.skip_nodes.clear();

        assert(index.skip_nodes.size() == 0);

        uint32_t word_location = 0;
        uint32_t running_post_bytes = 0;

        for (size_t i = 0; i < posts.size(); ++i) {
            if (i > 0 && i % SKIP_NODE_INTERVAL == 0) {
                index.skip_nodes.pushBack({word_location, running_post_bytes});
            }
            word_location += posts[i].delta;
            running_post_bytes += posts[i].bytesUTF8();
        }
    }

    char *write(char *buffer, char *end) const {
        populateSkipNodes();
        auto header = static_cast<const Derived *>(this)->makeHeader();
        header.num_skip_nodes = static_cast<uint32_t>(index.skip_nodes.size());

        // copy the header into buffer
        std::memcpy(buffer, &header, sizeof(header));
        buffer += sizeof(header);

        size_t skip_bytes = index.skip_nodes.size() * sizeof(Index::SkipNode);
        if (skip_bytes > 0) {
            memcpy(buffer, index.skip_nodes.data(), skip_bytes);
        }

        buffer += skip_bytes;
        Utf8 *utf8 = reinterpret_cast<Utf8 *>(buffer);
        Utf8 *utf8_end = reinterpret_cast<Utf8 *>(end);
        // copy posts in UTF8 encoding
        for (const auto &post : posts) {
            utf8 = post.writeUTF8(utf8, utf8_end);
        }
        return reinterpret_cast<char *>(utf8);
    }

    void writeTo(FILE *f) const {
        populateSkipNodes();
        auto header = static_cast<const Derived *>(this)->makeHeader();
        header.num_skip_nodes = static_cast<uint32_t>(index.skip_nodes.size());

        fwrite(&header, sizeof(header), 1, f);
        if (!index.skip_nodes.empty()) {
            fwrite(index.skip_nodes.data(), sizeof(Index::SkipNode), index.skip_nodes.size(), f);
        }
        static constexpr auto buffer_size = 2048;
        Utf8 buf[buffer_size];

        for (const auto &post : posts) {
            assert(buffer_size >= post.bytesUTF8());
            Utf8 *end = post.writeUTF8(buf, buf + sizeof(buf));
            fwrite(buf, 1, static_cast<size_t>(end - buf), f);
        }
    }

    const Self::vector<PostType> &getPosts() const { return posts; }

  protected:
    mutable Index index;
    mutable uint32_t cached_post_bytes = 0;
    Self::vector<PostType> posts;
};

//////////// inherited types /////////////
/**
Represents a token and all its associated data
*/
class PostingList : public PostingListBase<Post, PostingList> {
  public:
    /**
     * EFFECT: specifies how large this posting list is
     */
    static size_t PostingListBytesRequired(const PostingList &pl);

    /**
     * EFFECT: writes representation of this posting list to buffer
     * PostingList Disk Layout
     * struct DiskHeader
     *  list of skipnodes
     *  list of posts
     */
    static char *WritePostingList(char *buffer, char *bufferEnd, const PostingList &pl);

    /**
     * EFFECT: add a new post and track newly seen docs
     */
    void insertPost(WordPosition pos, DocumentNumber curr_doc);

    /**
     * EFFECT: Reconstructs a PostingList from a serialized buffer
     */
    static PostingList ReadPostingList(const char *buffer);

    uint32_t getNumDocOccurrences() const { return num_doc_occurrences; }
    uint32_t getSize() const { return cached_posting_list_size; }

    PostingList() : num_doc_occurrences(0), prev_doc(0) {};

  private:
    friend PostingListBase;
    PostingListDiskHeader makeHeader() const {
        return PostingListDiskHeader{
            .posting_list_size = cached_posting_list_size,
            .num_doc_occurrences = num_doc_occurrences,
            .num_skip_nodes = static_cast<uint32_t>(index.skip_nodes.size()),
            .num_posts = static_cast<uint32_t>(posts.size()),
        };
    }
    mutable uint32_t cached_posting_list_size = 0;
    uint32_t num_doc_occurrences;
    DocumentNumber prev_doc; // only needed for counting, don't write to memory

    WordPosition prev_pos = 0;
    bool has_prev = false;
};

inline const Self::ValueSerializer<PostingList>
    PostingListSerializer(PostingList::PostingListBytesRequired, PostingList::WritePostingList);

/**
Stores the end doc word position and document number
*/
class DocEndPostingList : public PostingListBase<DocEndPost, DocEndPostingList> {
  public:
    void insertDocEnd(WordPosition pos, DocumentNumber curr_doc);

  private:
    friend PostingListBase;
    DocEndDiskHeader makeHeader() const {
        return {static_cast<uint32_t>(index.skip_nodes.size()),
                static_cast<uint32_t>(posts.size())};
    }
    WordPosition prev_pos = 0;
    bool has_prev = false;
};

class AnchorTextPostingList : public PostingListBase<AnchorTextPost, AnchorTextPostingList> {
  public:
    void insertPost(WordPosition pos, uint8_t freq);

    /**
     * EFFECT: specifies how large this posting list is
     */
    static size_t length(const AnchorTextPostingList &pl) { return pl.bytesRequired(); }

    /**
     * EFFECT: writes representation of this posting list to buffer
     * PostingList Disk Layout
     * struct DiskHeader
     *  list of skipnodes
     */
    static char *writePl(char *buffer, char *bufferEnd, const AnchorTextPostingList &pl) {
        size_t needed = length(pl);
        assert(buffer + needed <= bufferEnd);
        return pl.write(buffer, bufferEnd);
    }

  private:
    friend PostingListBase;
    AnchorTextDiskHeader makeHeader() const { return {static_cast<uint32_t>(index.skip_nodes.size())}; }

    WordPosition prev_pos = 0;
    bool has_prev = false;
};

inline const Self::ValueSerializer<AnchorTextPostingList>
    AnchorTextPostingListSerializer(AnchorTextPostingList::length, AnchorTextPostingList::writePl);

struct DictionaryDiskHeader {
    std::size_t num_tokens;
    std::size_t num_unique_tokens;
    std::size_t doc_end_posting_list_bytes;
};

struct AnchorDictionaryDiskHeader {
    std::size_t doc_end_posting_list_bytes;
};