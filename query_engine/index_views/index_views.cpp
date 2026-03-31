#include "index_views.h"
#include "indexer.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "types.h"
#include <cstdint>
#include <optional>
#include <stdexcept>

std::optional<WordISR> DictionaryView::openISR(const char *token) const {
    if (!inverted_index_blob) {
        std::cerr << "Error: inverted_index_blob is nullptr" << std::endl;
        return std::nullopt;
    }
    const Self::GenericSerialTuple *tuple = inverted_index_blob->Find(token);
    if (!tuple) {
        std::cerr << "Error: inverted_index_blob does not contain " << token << std::endl;
        return std::nullopt;
    }

    return WordISR(reinterpret_cast<const uint8_t *>(tuple->ValueDataPtr()));
}

DocEndISR DictionaryView::openDocEndISR() const { return DocEndISR(end_doc_plv_start); }

size_t DictionaryView::getNumTokens() { return header->num_tokens; }

size_t DictionaryView::getNumUniqueTokens() { return header->num_unique_tokens; }

///////////// LinksView ////////////////////
LinksView::LinksView(const uint8_t *ptr)
    : file_start(ptr - sizeof(uint32_t)), num_links(*reinterpret_cast<const uint32_t *>(ptr)),
      offsets(reinterpret_cast<const Fileoffset *>(ptr + sizeof(uint32_t))) {};

uint32_t LinksView::getNumUrls() const { return num_links; }

IndexedLinkView LinksView::getUrl(uint32_t index) const {
    assert(0 <= index && index < num_links);
    const auto link_start = reinterpret_cast<const char *>(file_start + offsets[index]);
    const auto link_end = reinterpret_cast<const char *>(file_start + offsets[index + 1]);
    return IndexedLinkView(link_start, link_end);
}

///////////// IndexChunkView ////////////////////
IndexChunkView::IndexChunkView(const Self::string &filepath)
    : links(Self::UniquePtr<LinksView>()), dictionary(Self::UniquePtr<DictionaryView>()) {
    int fd = open(filepath.cstr(), O_RDONLY);
    if (fd == -1) {
        throw std::runtime_error(("Failed to open file: " + filepath + "\n").cstr());
    }
    struct stat st;
    fstat(fd, &st);
    filesize = st.st_size;

    void *mapped_region = mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mapped_region == MAP_FAILED) {
        throw std::runtime_error(("Failed to mmap file: " + filepath + "\n").cstr());
    }
    close(fd);
    buffer = static_cast<char *>(mapped_region);

    // verify validty of this file
    const uint32_t *magic = reinterpret_cast<const uint32_t *>(buffer);
    if (*magic != IndexChunkWriter::MAGIC_NUM) {
        throw std::runtime_error(("Magic numbers don't match for " + filepath + "\n").cstr());
    }

    // links is 1 uint32_t past start
    links = Self::UniquePtr<LinksView>::make(
        reinterpret_cast<const uint8_t *>(buffer + sizeof(uint32_t)));

    // dictionary starts from link_offsets[num_urls]
    dictionary = Self::UniquePtr<DictionaryView>::make(
        reinterpret_cast<const uint8_t *>(buffer + links->offsets[links->num_links]));
};

IndexChunkView::~IndexChunkView() { munmap(reinterpret_cast<void *>(buffer), filesize); }

const LinksView &IndexChunkView::getLinksView() const { return *links; }
const DictionaryView &IndexChunkView::getDictionaryView() const { return *dictionary; }
