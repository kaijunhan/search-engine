#pragma once

#include "disk_queue/disk_type.h"
#include "link_payload.h"
#include "string_lib/StringLib.h"
#include "types.h"
#include <cstdint>
#include <limits>

template <typename T>
concept Data = DiskData<T, uint8_t> && requires(const T data) {
    { data.score() } -> std::same_as<float>;
};

/**
Enforce alignment of data for LinkDataView to work
*/
template <typename T>
struct AlignedPtr {
    const T *ptr;

    explicit AlignedPtr(const void *p) : ptr(reinterpret_cast<const T *>(p)) {
        assert(reinterpret_cast<uintptr_t>(p) % alignof(T) == 0);
    }

    const T *operator->() const { return ptr; }
    const T &operator*() const { return *ptr; }
    const T *get() const { return ptr; }
    bool operator==(std::nullptr_t) const { return ptr == nullptr; }
    bool operator!=(std::nullptr_t) const { return ptr != nullptr; }
    bool operator==(const AlignedPtr &other) const { return ptr == other.ptr; }
    bool operator!=(const AlignedPtr &other) const { return ptr != other.ptr; }
    explicit operator bool() const { return ptr != nullptr; }

    static_assert(alignof(T) <= alignof(std::max_align_t));
};

/**
 * Single source of truth for URL encoding/decoding to a buffer
 */
namespace LinkCodec {
    inline uint8_t write(const Self::string &link, char *buf, const char *end) {
        if (!link.startsWith("https://") || link.size() >= std::numeric_limits<uint8_t>::max()) {
            return 0;
        }
        const uint8_t len = static_cast<uint8_t>(link.size() - HTTPS_LEN);
        if (buf + len > end) {
            return 0;
        }
        std::memcpy(buf, link.data() + HTTPS_LEN, len);
        return len;
    }

    inline Self::string read(const char *buf, uint8_t size) {
        Self::string result;
        assert(size + HTTPS_LEN <= std::numeric_limits<uint8_t>::max());
        result.reserve(HTTPS_LEN + size);
        result += "https://";
        result.append(buf, size);
        return result;
    }

    inline Self::string_view view(const char *buf, uint8_t size) { return {buf, size}; }

    inline uint8_t encodingSize(const Self::string &link) {
        assert(link.startsWith("https://"));
        assert(link.size() <= MAX_URL_LENGTH_ALLOWED);
        return static_cast<uint8_t>(link.size() - HTTPS_LEN);
    }

    // Hostname from full link (e.g. "https://example.com/path" -> "example.com")
    inline Self::string_view hostname(const Self::string &link) {
        if (!link.startsWith("https://")) {
            return {};
        }
        size_t end = link.find('/', HTTPS_LEN);
        if (end == Self::string::npos) {
            end = link.size();
        }
        return {link.cstr() + HTTPS_LEN, end - HTTPS_LEN};
    }

    // Hostname from stripped view (e.g. "example.com/path" -> "example.com")
    inline Self::string_view hostname(const Self::string_view &stripped) {
        size_t slash = stripped.find('/');
        return {stripped.data(), slash == Self::string_view::npos ? stripped.size() : slash};
    }

} // namespace LinkCodec

namespace LinkUtils {
    template <Data T>
    uint32_t score(const Self::string &link, const T &data) {
        if (link.size() > MAX_URL_LENGTH_ALLOWED) {
            return 0;
        }
        int index = 0;
        // more nesting = worse, measured by seeing how many '/' are in the resource path
        uint8_t resource_nest_measure = 0;
        // more special chars = worse, measured by going through the url and matching against
        // ascii ranges
        uint8_t non_alphanum_chars = 0;
        uint8_t non_ascii_chars = 0;
        uint8_t num_percent_encode = 0;

        const auto incrIfUnknownByte = [&](Self::string_view view) {
            if (!percent_encoding_set.contains(view)) {
                // %xx is not a byte we care about
                num_percent_encode++;
            }
        };

        // host starts here, adv to either / or :
        const int host_index_start = index;
        for (; index < link.size() && link[index] != '/' && link[index] != ':'; ++index) {
            if (link[index] == '%') {
                if (index + 2 < link.size()) [[likely]] {
                    incrIfUnknownByte(Self::string_view{&link[index + 1], 2});
                }
                index += 2;
                continue;
            }
            const char c = link[index];
            if (static_cast<int>(c) >= 128) [[unlikely]] {
                ++non_ascii_chars;
            } else if (!(ascii_alphanum_table[static_cast<unsigned char>(c)] || c == '.')) {
                ++non_alphanum_chars;
            }
        }
        Self::string_view host = {&link[host_index_start],
                                  static_cast<size_t>(index - host_index_start)};
        const auto tld_tier = get_domain_tierlist(host);

        if (index < link.size() && link[index] == ':') { // port provided
            // adv to start of path
            for (; index < link.size() && link[index] != '/'; ++index) {
            };
        }
        if (++index < link.size()) {
            // path starts here
            for (; index < link.size() && link[index] != '?'; ++index) {
                if (link[index] == '%') {
                    if (index + 2 < link.size()) [[likely]] {
                        incrIfUnknownByte(Self::string_view{&link[index + 1], 2});
                    }
                    index += 2;
                    continue;
                }
                const char c = link[index];
                switch (c) {
                case '.':
                    non_alphanum_chars++;
                    break;
                case '/':
                    resource_nest_measure++;
                    break;
                default:
                    if (!(ascii_alphanum_table[static_cast<unsigned char>(c)])) [[unlikely]] {
                        non_alphanum_chars++;
                    } else if (static_cast<int>(c) >= 128) [[unlikely]] {
                        non_ascii_chars++;
                    }
                }
            };
            // query starts here, ntg to do for now
            ++index;
        }
        const size_t query_size = (index < link.size()) ? link.size() - index : 0;
        const float total =
            calc_linkdata_score(link.size(), tld_tier, resource_nest_measure, non_ascii_chars,
                                non_alphanum_chars, query_size, num_percent_encode) +
            data.score();
        return static_cast<uint32_t>(std::max(0.0f, total));
    }

    template <Data T>
    LinkTierList getLinkTier(const Self::string &link, const T &data) {
        if (link.size() <= MAX_URL_LENGTH_ALLOWED) {
            if constexpr (std::is_same_v<T, PreCrawlData>) {
                return generatePrecrawlTier(score(link, data));
            } else if constexpr (std::is_same_v<T, PostCrawlData>) {
                return generatePostCrawlTier(score(link, data));
            } else if constexpr (std::is_same_v<T, StaticRankingData>) {
                return generateStaticIndexTier(score(link, data));
            }
        }
        return LinkTierList::Discard;
    }
}; // namespace LinkUtils

/**
 * Non-owning view into an existing encoded buffer
 * Assumes that buffer outlives this type
 */
template <Data T>
struct LinkDataView {
    AlignedPtr<T> data;
    Self::string_view link; // LinkCodec::view of url

    LinkDataView() : data(nullptr), link() {};

    LinkDataView(const char *buffer, const char *end) : data(buffer) {
        assert(buffer && end);
        const uint8_t data_size = data->encodingSize();
        assert(data_size == sizeof(T));
        uint8_t link_len;
        memcpy(&link_len, buffer + data_size, sizeof(uint8_t));
        assert(buffer + data_size + sizeof(uint8_t) + link_len <= end);
        link = LinkCodec::view(buffer + data_size + sizeof(uint8_t), link_len);
    }

    LinkDataView(LinkDataView &&other) noexcept : data(other.data), link(other.link) {
        // Invalidate other's view
        other.data = AlignedPtr<T>(nullptr);
        other.link = {};
    }

    LinkDataView &operator=(LinkDataView &&other) noexcept {
        if (this != &other) {
            data = other.data;
            link = other.link;
            other.data = AlignedPtr<T>(nullptr);
            other.link = {};
        }
        return *this;
    }

    Self::string_view getHostname() const { return LinkCodec::hostname(link); }

    Self::string getLink() const {
        return LinkCodec::read(link.data(), static_cast<uint8_t>(link.size()));
    }

    LinkTierList getLinkTier() { return LinkUtils::getLinkTier(link, *data); }

    uint32_t score() { return LinkUtils::score(link, *data); }

    friend std::ostream &operator<<(std::ostream &os, const LinkDataView &v) {
        os << *v.data << ", Link: " << v.link;
        return os;
    }
};

/**
Struct to represent data and a link
Encodes and decodes data + link to reduce size when writing/reading to buffer
writes as: [ data ][ link ]
[ data ]: LinkPayload (must have read, write, encodingSize, see concept above)
[ link ]: url encoded by LinkCodec
*/
template <Data T>
struct LinkData {
    T data;
    Self::string link;

    static LinkData read(const char *buffer, const char *end) {
        assert(buffer && end && buffer < end);
        T data = T::read(buffer, end);
        const uint8_t data_size = data.encodingSize();
        // read stored link_len so we don't include padding bytes in the link
        uint8_t link_len;
        memcpy(&link_len, buffer + data_size, sizeof(uint8_t));
        assert(buffer + data_size + sizeof(uint8_t) + link_len <= end);
        return LinkData{std::move(data),
                        LinkCodec::read(buffer + data_size + sizeof(uint8_t), link_len)};
    }

    /**
     * Write encoded data into buffer if possible and return total size in bytes written.
     * NOTE: we must keep [T data] aligned otherwise we break our LinkDataView
     * Format: [ T data ][ uint8_t link_len ][ char[link_len] ][ pad to alignof(T) ]
     * Padding ensures the next T is always aligned
     */
    uint8_t write(char *buffer, const char *end) const {
        assert(buffer && end);
        const uint8_t size_to_write = encodingSize();
        assert(size_to_write % alignof(T) == 0);
        if (buffer + size_to_write > end || size_to_write == 0) {
            return 0;
        }
        uint8_t offset = data.write(buffer, end);
        if (offset == 0) {
            return 0;
        }
        const uint8_t link_size = LinkCodec::encodingSize(link);
        memcpy(buffer + offset, &link_size, sizeof(uint8_t));
        offset += sizeof(uint8_t);
        offset += LinkCodec::write(link, buffer + offset, end);
        // add zero padding bytes (size_to_write already accounts for alignment)
        memset(buffer + offset, 0, size_to_write - offset);
        return size_to_write;
    }

    uint8_t encodingSize() const {
        const uint8_t link_size = LinkCodec::encodingSize(link);
        assert(link_size > 0);
        // sizeof(StaticRankingData) +1 + max_link_size is 179 <= UINT8_MAX
        const uint8_t unpadded = data.encodingSize() + sizeof(uint8_t) + link_size;
        const uint8_t align_minus1 = alignof(T) - 1;
        return (unpadded + align_minus1) & ~(align_minus1);
    }

    LinkTierList getLinkTier() const { return LinkUtils::getLinkTier(link, data); }

    uint32_t score() const { return LinkUtils::score(link, data); }

    Self::string_view getHostname() const { return LinkCodec::hostname(link); }

    friend std::ostream &operator<<(std::ostream &os, const LinkData &record) {
        os << record.data << ", Link: " << record.link;
        return os;
    }
};

using DiscoveredLink = LinkData<PreCrawlData>;
using StoredLink = LinkData<PostCrawlData>;
using IndexedLink = LinkData<StaticRankingData>;

using DiscoveredLinkView = LinkDataView<PreCrawlData>;
using StoredLinkView = LinkDataView<PostCrawlData>;
using IndexedLinkView = LinkDataView<StaticRankingData>;