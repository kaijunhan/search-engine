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
};

//////////// end doc posting list types //////////////

struct EndDocDiskHeader {
    uint32_t num_skip_nodes;
    uint32_t num_posts;
};

struct DocEndPost {
    static inline constexpr uint32_t sentinel = 0;

    uint32_t delta;
    DocumentNumber doc_num;
    Self::vector<Self::string> title;

    Utf8 *writeUTF8(Utf8 *start, Utf8 *end) const {
        uint32_t size = bytesUTF8WithoutLengthPrefix();
        start = WriteUtf8(start, size, end);
        start = WriteUtf8(start, delta, end);
        start = WriteUtf8(start, doc_num, end);
        size_t n = title.size();
        for (size_t i = 0; i < n; ++i) {
            const auto &t = title[i];
            // write size then the char
            start = WriteUtf8(start, t.size(), end);
            for (auto c : t) {
                assert(static_cast<int>(c) < 128);
                start = WriteUtf8(start, c, end);
            }
        }
        return WriteUtf8(start, sentinel, end);
    }

    uint32_t bytesUTF8() const {
        const auto size = bytesUTF8WithoutLengthPrefix();
        return size + SizeOfUtf8(size);
    }

    uint32_t bytesUTF8WithoutLengthPrefix() const {
        uint32_t title_size = 0;
        uint32_t title_prefix_size = 0;
        for (const auto &t : title) {
            // NOTE: HUGE assumption here -> title words are regular ASCII (char value < 128)
            // this means that we don't support non-english titles (which we shouldn't index by
            // default) this also allows us to use string_views on the underlying since UTF8 and
            // char encoding for 1 byte is the same
            title_prefix_size += SizeOfUtf8(t.size());
            title_size += t.size();
        }
        // + 1 for sentinel
        return SizeOfUtf8(delta) + SizeOfUtf8(doc_num) + title_size + title_prefix_size + 1;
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
        assert(index.skip_nodes.size() ==
               0); // no other function anywhere should have touched skip nodes

        // Clear and recompute skip nodes
        // index.skip_nodes.clear();

        cached_post_bytes = 0;
        uint32_t word_location = 0;

        for (size_t i = 0; i < posts.size(); ++i) {
            if (i > 0 && i % SKIP_NODE_INTERVAL == 0) {
                index.skip_nodes.pushBack(
                    {word_location, static_cast<uint32_t>(cached_post_bytes)});
            }
            word_location += posts[i].delta;
            cached_post_bytes += posts[i].bytesUTF8();
        }

        auto header = static_cast<const Derived *>(this)->makeHeader();
        size_t total = sizeof(header);
        total += index.skip_nodes.size() * sizeof(Index::SkipNode);
        total += cached_post_bytes;
        return total;
    }

    char *write(char *buffer, char *end) const {
        auto header = static_cast<const Derived *>(this)->makeHeader();
        // copy the header into buffer
        std::memcpy(buffer, &header, sizeof(header));
        buffer += sizeof(header);

        // copy skip nodes (populated by bytesRequired())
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
        auto header = static_cast<const Derived *>(this)->makeHeader();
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
};

inline const Self::ValueSerializer<PostingList>
    PostingListSerializer(PostingList::PostingListBytesRequired, PostingList::WritePostingList);

/**
Stores the end doc word position and document number
*/
class EndDocPostingList : public PostingListBase<DocEndPost, EndDocPostingList> {
  public:
    void insertDocEnd(WordPosition pos, DocumentNumber curr_doc,
                      Self::vector<Self::string> &&title);
    char *write(char *buffer, char *end);

  private:
    friend PostingListBase;
    EndDocDiskHeader makeHeader() const {
        return {static_cast<uint32_t>(index.skip_nodes.size()),
                static_cast<uint32_t>(posts.size())};
    }
};

struct DictionaryDiskHeader {
    std::size_t num_tokens;
    std::size_t num_unique_tokens;
    std::size_t end_doc_posting_list_bytes;
};
