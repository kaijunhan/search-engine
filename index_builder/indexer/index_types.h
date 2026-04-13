#pragma once

#include "GenericHashBlob.h"
#include "base_index_types.h"
#include "types.h"
#include "utf8.h"
#include <concepts>
#include <cstdint>
#include <cstring>

template <typename T>
concept PostConcept = requires(T t, Utf8 *start, Utf8 *end) {
    { t.writeUTF8(start, end) } -> std::same_as<Utf8 *>;
    { t.bytesUTF8() } -> std::same_as<uint32_t>;
};

template <PostConcept PostType, typename Derived>
class PostingListBase {
  public:
    /**
    EFFECT: Calculates the bytes required to serialiaze this, caching all results
    MODIFIES: cached_post_bytes and cached_posting_list_size and cached_num_skip_nodes
    */
    size_t bytesRequired() const {
        // get header size
        size_t total = static_cast<const Derived *>(this)->getHeaderSize();

        // get index size
        const auto num_skip_nodes =
            (posts.size() > 0) ? (posts.size() - 1) / SKIP_NODE_INTERVAL : 0;
        total += num_skip_nodes * sizeof(Index::SkipNode);

        // get post size
        for (size_t i = 0; i < posts.size(); ++i) {
            total += posts[i].bytesUTF8();
        }
        return total;
    }

    Index buildIndex() const {
        Index res;
        uint32_t word_location = 0;
        uint32_t running_post_bytes = 0;

        for (size_t i = 0; i < posts.size(); ++i) {
            if (i > 0 && i % SKIP_NODE_INTERVAL == 0) {
                res.skip_nodes.pushBack({word_location, running_post_bytes});
            }
            word_location += posts[i].delta;
            running_post_bytes += posts[i].bytesUTF8();
        }
        return res;
    }

    void writeTo(FILE *f) const {
        Self::string buffer(bytesRequired());
        // double serialize but should be fine -> better data integrity/less bugs
        write(buffer.data(), buffer.data() + buffer.size());
        fwrite(buffer.data(), sizeof(char), buffer.size(), f);
    }

    const Self::vector<PostType> &getPosts() const { return posts; }

  protected:
    Self::vector<PostType> posts;

    char *write(char *buffer, char *end) const {
        auto *child = static_cast<const Derived *>(this);
        const auto header_size = child->getHeaderSize();
        char *curr = buffer + header_size;
        // skip header until we know size

        // copy index
        Index index = buildIndex();
        if (index.skip_nodes.size() > 0) {
            size_t skip_bytes = index.skip_nodes.size() * sizeof(Index::SkipNode);
            assert(curr + skip_bytes <= end);
            std::memcpy(curr, index.skip_nodes.data(), skip_bytes);
            curr += skip_bytes;
        }

        // copy posts in UTF8 encoding
        Utf8 *utf8 = reinterpret_cast<Utf8 *>(curr);
        Utf8 *utf8_end = reinterpret_cast<Utf8 *>(end);
        for (const auto &post : posts) {
            utf8 = post.writeUTF8(utf8, utf8_end);
        }

        // utf8 is now at end
        curr = reinterpret_cast<char *>(utf8);
        assert(curr <= end);
        const auto header_data = PostingListDiskCommon{
            static_cast<uint32_t>(curr - buffer), static_cast<uint32_t>(index.skip_nodes.size()),
            static_cast<uint32_t>(posts.size())};
        auto header = child->makeHeader(header_data);
        assert(header_size == sizeof(child->makeHeader(header_data)));

        // copy the header into buffer
        std::memcpy(buffer, &header, sizeof(header));
        return curr;
    }
};

/////////////////////////////////////////////////////////////////////////////////////////////

/**
Represents a token and all its associated data
*/
class PostingList : public PostingListBase<Post, PostingList> {
  public:
    /**
     * EFFECT: specifies how large this posting list is
     */
    static size_t postingListBytesRequired(const PostingList &pl) { return pl.bytesRequired(); }

    /**
     * EFFECT: writes representation of this posting list to buffer
     * PostingList Disk Layout
     * struct DiskHeader
     *  list of skipnodes
     *  list of posts
     */
    static char *writePostingList(char *buffer, char *bufferEnd, const PostingList &pl) {
        size_t needed = postingListBytesRequired(pl);
        assert(buffer + needed <= bufferEnd);
        return pl.write(buffer, buffer + needed);
    }

    /**
     * EFFECT: add a new post and track newly seen docs
     */
    void insertPost(WordPosition pos, DocumentNumber curr_doc);

    /**
     * EFFECT: Reconstructs a PostingList from a serialized buffer
     */
    static PostingList ReadPostingList(const char *buffer);

    uint32_t getNumDocOccurrences() const { return num_doc_occurrences; }

    PostingList() : num_doc_occurrences(0), prev_doc(0) {};

  private:
    friend PostingListBase;
    PostingListDiskHeader makeHeader(const PostingListDiskCommon &common) const {
        return PostingListDiskHeader{
            .posting_list_size = common.posting_list_size,
            .num_doc_occurrences = num_doc_occurrences,
            .num_skip_nodes = common.num_skip_nodes,
            .num_posts = common.num_posts,
        };
    }

    uint32_t getHeaderSize() const { return sizeof(PostingListDiskHeader); }

    uint32_t num_doc_occurrences;
    DocumentNumber prev_doc; // only needed for counting, don't write to memory

    WordPosition prev_pos = 0;
    bool has_prev = false;
};

inline const Self::ValueSerializer<PostingList>
    PostingListSerializer(PostingList::postingListBytesRequired, PostingList::writePostingList);

/////////////////////////////////////////////////////////////////////////////////////////////

/**
Stores the end doc word position and document number
*/
class DocEndPostingList : public PostingListBase<DocEndPost, DocEndPostingList> {
  public:
    void insertDocEnd(WordPosition pos, DocumentNumber curr_doc);

  private:
    friend PostingListBase;

    DocEndDiskHeader makeHeader(const PostingListDiskCommon &common) const {
        return DocEndDiskHeader{
            .num_skip_nodes = common.num_skip_nodes,
            .num_posts = common.num_posts,
        };
    }

    uint32_t getHeaderSize() const { return sizeof(DocEndDiskHeader); }

    WordPosition prev_pos = 0;
    bool has_prev = false;
};

/////////////////////////////////////////////////////////////////////////////////////////////

class AnchorTextPostingList : public PostingListBase<AnchorTextPost, AnchorTextPostingList> {
  public:
    void insertPost(WordPosition pos, uint8_t freq);

    /**
     * EFFECT: specifies how large this posting list is
     */
    static size_t postingListBytesRequired(const AnchorTextPostingList &pl) {
        return pl.bytesRequired();
    }

    /**
     * EFFECT: writes representation of this posting list to buffer
     * PostingList Disk Layout
     * struct DiskHeader
     *  list of skipnodes
     */
    static char *writePostingList(char *buffer, char *bufferEnd, const AnchorTextPostingList &pl) {
        size_t needed = postingListBytesRequired(pl);
        assert(buffer + needed <= bufferEnd);
        return pl.write(buffer, buffer + needed);
    }

  private:
    friend PostingListBase;
    AnchorTextDiskHeader makeHeader(const PostingListDiskCommon &common) const {
        return AnchorTextDiskHeader{.posting_list_size = common.posting_list_size,
                                    .num_skip_nodes = common.num_skip_nodes};
    }

    uint32_t getHeaderSize() const { return sizeof(AnchorTextDiskHeader); }

    WordPosition prev_pos = 0;
    bool has_prev = false;
    mutable uint32_t cached_posting_list_size = 0;
};

inline const Self::ValueSerializer<AnchorTextPostingList>
    AnchorTextPostingListSerializer(AnchorTextPostingList::postingListBytesRequired,
                                    AnchorTextPostingList::writePostingList);

class AnchorDocEndPostingList : public PostingListBase<AnchorDocEndPost, AnchorDocEndPostingList> {
  public:
    void insertDocEnd(WordPosition pos, DocumentNumber curr_doc,
                      WordPosition corresponding_doc_end);

  private:
    friend PostingListBase;

    AnchorDocEndDiskHeader makeHeader(const PostingListDiskCommon &common) const {
        return AnchorDocEndDiskHeader{
            .num_skip_nodes = common.num_skip_nodes,
            .num_posts = common.num_posts,
        };
    }

    uint32_t getHeaderSize() const { return sizeof(AnchorDocEndDiskHeader); }

    WordPosition prev_pos = 0;
    bool has_prev = false;
};