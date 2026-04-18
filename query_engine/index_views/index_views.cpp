#include "index_views.h"
#include "Common.h"
#include "StringLib.h"
#include "indexer.h"
#include "leaf_ISR.h"
#include "smart_ptr.h"
#include "types.h"
#include <cstdint>
#include <optional>
#include <stdexcept>

DictionaryView::DictionaryView(const Self::string &filepath) {
    int fd = open(filepath.cstr(), O_RDONLY);
    if (fd == -1) {
        throw std::runtime_error(("Failed to open file: " + filepath + "\n").cstr());
    }
    struct stat st;
    fstat(fd, &st);
    filesize = st.st_size;

    void *mapped_region = mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
    madvise(mapped_region, st.st_size, MADV_RANDOM);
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
    inverted_index_blob = reinterpret_cast<const Self::GenericHashBlob *>(
        buffer + sizeof(DictionaryDiskHeader) + header->doc_end_posting_list_bytes);
}

DictionaryView::~DictionaryView() { munmap(reinterpret_cast<void *>(buffer), filesize); }

Self::UniquePtr<WordISR> DictionaryView::openISR(const char *token) const {
    if (!inverted_index_blob || !inverted_index_blob->NumberOfBuckets) {
        return Self::UniquePtr<WordISR>();
    }
    const Self::GenericSerialTuple *tuple = inverted_index_blob->Find(token);
    if (!tuple) {
        return Self::UniquePtr<WordISR>();
    }

    return Self::UniquePtr<WordISR>(
        new RegularWordISR(reinterpret_cast<const uint8_t *>(tuple->ValueDataPtr())));
}

Self::UniquePtr<DocEndISR> DictionaryView::openDocEndISR() const {
    return Self::UniquePtr<DocEndISR>(
        new RegularDocEndISR(end_doc_plv_start, header->doc_end_posting_list_bytes));
}

size_t DictionaryView::getNumTokens() const { return header->num_tokens; }

size_t DictionaryView::getNumUniqueTokens() const { return header->num_unique_tokens; }

///////////// LinksView ////////////////////
LinksView::LinksView(const Self::string &filepath) {
    int fd = open(filepath.cstr(), O_RDONLY);
    if (fd == -1) {
        throw std::runtime_error(("Failed to open file: " + filepath + "\n").cstr());
    }
    struct stat st;
    fstat(fd, &st);
    filesize = st.st_size;

    void *mapped_region = mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
    madvise(mapped_region, st.st_size, MADV_RANDOM);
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

    num_links =
        *reinterpret_cast<const uint32_t *>(file_start + sizeof(IndexChunkWriter::MAGIC_NUM));
    offsets = reinterpret_cast<const LinkRange *>(file_start + sizeof(IndexChunkWriter::MAGIC_NUM) +
                                                  sizeof(uint32_t));
    file_end = file_start + filesize;
}

LinksView::~LinksView() { munmap(reinterpret_cast<void *>(file_start), filesize); }

uint32_t LinksView::getNumUrls() const { return num_links; }

IndexedLinkView LinksView::getUrl(uint32_t index) const {
    assert(0 <= index && index < num_links);
    const auto entry_start = reinterpret_cast<const char *>(file_start + offsets[index].start);
    const auto entry_end = reinterpret_cast<const char *>(file_start + offsets[index].end);
    // note on layout:
    // padding is not needed here but its from LinkData's write, would only waste about 3 bytes max
    // <---------------------IndexedLink----------------------v---->
    // [StaticRankingData data][uint8_t len][char url[len]][padding][title, desc stuff][padding]
    //  ^                                                            ^
    // entry_start                                                entry_end
    return IndexedLinkView(entry_start, entry_end);
}

LinksView::TitleAndDesc LinksView::getTitleAndDescription(uint32_t index) const {
    assert(0 <= index && index < num_links);
    auto curr_offset = file_start + offsets[index].end;
    TitleAndDesc res;
    uint8_t num, word_len;
    // get num title words
    std::memcpy(&num, curr_offset, sizeof(uint8_t));
    curr_offset += sizeof(uint8_t);
    res.title.reserve(num);
    // get each title word
    for (uint8_t i = 0; i < num; ++i) {
        std::memcpy(&word_len, curr_offset, sizeof(uint8_t));
        curr_offset += sizeof(uint8_t);
        res.title.emplaceBack(curr_offset, word_len);
        curr_offset += word_len;
    }
    // get num desc words
    std::memcpy(&num, curr_offset, sizeof(uint8_t));
    curr_offset += sizeof(uint8_t);
    res.desc.reserve(num);
    for (uint8_t i = 0; i < num; ++i) {
        std::memcpy(&word_len, curr_offset, sizeof(uint8_t));
        curr_offset += sizeof(uint8_t);
        res.desc.emplaceBack(curr_offset, word_len);
        curr_offset += word_len;
    }
    const char *expected_end =
        (index + 1 < num_links) ? file_start + offsets[index + 1].start : file_start + filesize;
    assert(curr_offset <= expected_end);
    return res;
}

uint64_t LinksView::getSummaryHash(uint32_t index) const {
    assert(0 <= index && index < num_links);
    const auto *curr = file_start + offsets[index].end;
    auto host = getUrl(index).getHostname();
    uint8_t num_title_words;
    std::memcpy(&num_title_words, curr, sizeof(uint8_t));
    curr += sizeof(uint8_t);
    const char *title_start = curr;
    for (uint8_t i = 0; i < num_title_words; ++i) {
        uint8_t word_len;
        std::memcpy(&word_len, curr, sizeof(uint8_t));
        curr += sizeof(uint8_t) + word_len;
    }
    uint64_t res = strHash(host);
    hash_combine(res, strHash(Self::string_view(title_start, curr - title_start)));
    return res;
}

///////////// AnchorView ////////////////////

AnchorView::AnchorView(const Self::string &filepath) {
    int fd = open(filepath.cstr(), O_RDONLY);
    if (fd == -1) {
        throw std::runtime_error(("Failed to open file: " + filepath + "\n").cstr());
    }
    struct stat st;
    fstat(fd, &st);
    filesize = st.st_size;

    void *mapped_region = mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
    madvise(mapped_region, st.st_size, MADV_RANDOM);
    if (mapped_region == MAP_FAILED) {
        throw std::runtime_error(("Failed to mmap file: " + filepath + "\n").cstr());
    }
    close(fd);
    buffer = static_cast<char *>(mapped_region);

    header = reinterpret_cast<const AnchorDictionaryDiskHeader *>(buffer);
    end_doc_plv_start =
        reinterpret_cast<const uint8_t *>(buffer + sizeof(AnchorDictionaryDiskHeader));
    inverted_index_blob = reinterpret_cast<const Self::GenericHashBlob *>(
        buffer + sizeof(AnchorDictionaryDiskHeader) + header->doc_end_posting_list_bytes);
}

AnchorView::~AnchorView() { munmap(reinterpret_cast<void *>(buffer), filesize); }

Self::UniquePtr<WordISR> AnchorView::openISR(const char *token) const {
    if (!inverted_index_blob || !inverted_index_blob->NumberOfBuckets) {
        return Self::UniquePtr<WordISR>();
    }
    const Self::GenericSerialTuple *tuple = inverted_index_blob->Find(token);
    if (!tuple) {
        return Self::UniquePtr<WordISR>();
    }

    return Self::UniquePtr<WordISR>(
        new AnchorWordISR(reinterpret_cast<const uint8_t *>(tuple->ValueDataPtr())));
}

Self::UniquePtr<DocEndISR> AnchorView::openDocEndISR() const {
    return Self::UniquePtr<DocEndISR>(
        new AnchorDocEndISR(end_doc_plv_start, header->doc_end_posting_list_bytes));
}

///////////// IndexChunkView ////////////////////
IndexChunkView::IndexChunkView(const Self::string &dirpath) {
    links = Self::UniquePtr<LinksView>::make(dirpath + "/" + IndexChunkWriter::links_filename);
    dictionary = Self::UniquePtr<DictionaryView>::make(dirpath + "/" +
                                                       IndexChunkWriter::dictionary_filename);
    anchor_dict =
        Self::UniquePtr<AnchorView>::make(dirpath + "/" + IndexChunkWriter::anchor_filename);
}

const LinksView &IndexChunkView::getLinksView() const { return *links; }
const DictionaryView &IndexChunkView::getDictionaryView() const { return *dictionary; }
const AnchorView &IndexChunkView::getAnchorView() const { return *anchor_dict; }
