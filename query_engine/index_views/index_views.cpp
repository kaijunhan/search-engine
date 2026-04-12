#include "index_views.h"
#include "indexer.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "types.h"
#include <cstdint>
#include <optional>
#include <stdexcept>

DictionaryView::DictionaryView(const Self::string& filepath) {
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
    // const uint32_t *magic = reinterpret_cast<const uint32_t *>(buffer);
    // if (*magic != IndexChunkWriter::MAGIC_NUM) {
    //     throw std::runtime_error(("Magic numbers don't match for " + filepath + "\n").cstr());
    // }

    header = reinterpret_cast<const DictionaryDiskHeader *>(buffer);
    end_doc_plv_start = reinterpret_cast<const uint8_t *>(buffer + sizeof(DictionaryDiskHeader));
    inverted_index_blob = reinterpret_cast<const Self::GenericHashBlob *>(buffer + sizeof(DictionaryDiskHeader) + header->doc_end_posting_list_bytes);
}

DictionaryView::~DictionaryView() { munmap(reinterpret_cast<void *>(buffer), filesize); }

std::optional<WordISR> DictionaryView::openISR(const char *token) const {
    if (!inverted_index_blob) {
        return std::nullopt;
    }
    const Self::GenericSerialTuple *tuple = inverted_index_blob->Find(token);
    if (!tuple) {
        return std::nullopt;
    }

    return WordISR(reinterpret_cast<const uint8_t *>(tuple->ValueDataPtr()));
}

DocEndISR DictionaryView::openDocEndISR() const { return DocEndISR(end_doc_plv_start, header->doc_end_posting_list_bytes); }

size_t DictionaryView::getNumTokens() { return header->num_tokens; }

size_t DictionaryView::getNumUniqueTokens() { return header->num_unique_tokens; }

///////////// LinksView ////////////////////
LinksView::LinksView(const Self::string& filepath) {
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
    file_start = static_cast<char *>(mapped_region);

    // verify validty of this file
    const uint32_t *magic = reinterpret_cast<const uint32_t *>(file_start);
    if (*magic != IndexChunkWriter::MAGIC_NUM) {
        throw std::runtime_error(("Magic numbers don't match for " + filepath + "\n").cstr());
    }

    num_links = *reinterpret_cast<const uint32_t *>(file_start + sizeof(IndexChunkWriter::MAGIC_NUM));
    offsets = reinterpret_cast<const Fileoffset *>(file_start + sizeof(IndexChunkWriter::MAGIC_NUM) + sizeof(uint32_t));
}

LinksView::~LinksView() { munmap(reinterpret_cast<void *>(file_start), filesize); }

uint32_t LinksView::getNumUrls() const { return num_links; }

//[uint16_t size][LinkData linkdata][title vec][description vec]
IndexedLinkView LinksView::getUrl(uint32_t index) const {
    assert(0 <= index && index < num_links);
    const auto entry_start = reinterpret_cast<const char *>(file_start + offsets[index]);
    const auto entry_end = reinterpret_cast<const char *>(file_start + offsets[index + 1]);

    uint8_t size;
    memcpy(&size, entry_start, sizeof(uint8_t)); // FIXME:

    const char *linkdata_start = entry_start + sizeof(uint8_t);
    const char *linkdata_end   = linkdata_start + size;

    assert(linkdata_end <= entry_end);

    return IndexedLinkView(linkdata_start, linkdata_end);
}

///////////// AnchorView ////////////////////

AnchorView::AnchorView(const Self::string& filepath) {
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

    header = reinterpret_cast<const AnchorDictionaryDiskHeader *>(buffer);
    end_doc_plv_start = reinterpret_cast<const uint8_t *>(buffer + sizeof(AnchorDictionaryDiskHeader));
    inverted_index_blob = reinterpret_cast<const Self::GenericHashBlob *>(buffer + sizeof(AnchorDictionaryDiskHeader) + header->doc_end_posting_list_bytes);
}

AnchorView::~AnchorView() { munmap(reinterpret_cast<void *>(buffer), filesize); }

std::optional<WordISR> AnchorView::openISR(const char *token) const {
    if (!inverted_index_blob) {
        return std::nullopt;
    }
    const Self::GenericSerialTuple *tuple = inverted_index_blob->Find(token);
    if (!tuple) {
        return std::nullopt;
    }

    return WordISR(reinterpret_cast<const uint8_t *>(tuple->ValueDataPtr()));
}

DocEndISR AnchorView::openDocEndISR() const { return DocEndISR(end_doc_plv_start, header->doc_end_posting_list_bytes); }

///////////// IndexChunkView ////////////////////
IndexChunkView::IndexChunkView(const Self::string &dirpath){
    links = std::move(Self::UniquePtr<LinksView>::make(dirpath + "links.dat"));
    dictionary = std::move(Self::UniquePtr<DictionaryView>::make(dirpath + "dict.dat"));
    anchor_dict = std::move(Self::UniquePtr<AnchorView>::make(dirpath + "anchor_dict.dat"));
};

const LinksView &IndexChunkView::getLinksView() const { return *links; }
const DictionaryView &IndexChunkView::getDictionaryView() const { return *dictionary; }
const AnchorView &IndexChunkView::getAnchorView() const { return *anchor_dict; }
