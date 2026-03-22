#include "indexer.h"
#include "GenericHashBlob.h"
#include "HashTable.h"
#include "StringLib.h"
#include "types.h"
#include <cstdint>
#include <cstdio>

// might have to change this to convert to cstring for parsed object
void IndexChunkWriter::insert(HtmlParser &&parsed_object, LinkData &&data) {
    // we use 0-index for doc_num
    const DocumentNumber doc_num = static_cast<DocumentNumber>(link_data_list.size());
    link_data_list.pushBack(data);
    // we order titles then regular words
    for (auto &title_word : parsed_object.titleWords) {
        // back decorate with Title token
        title_word.pushBack(static_cast<char>(TokenType::Title));
        inverted_word_index[title_word].insertPost(num_tokens++, doc_num);
    }
    for (const auto &word : parsed_object.words) {
        inverted_word_index[word].insertPost(num_tokens++, doc_num);
    }
    static auto end_token = Self::string(1, static_cast<char>(TokenType::EndOfDoc));
    inverted_word_index[end_token].insertPost(
        num_tokens++, doc_num); // keep doc end as its own token for phrase ISR to work
}

void IndexChunkWriter::write(const Self::string &filepath) {
    FILE *f = fopen(filepath.cstr(), "wb"); // "wb" = write binary
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    const static uint32_t placeholder = 0;
    fwrite(&placeholder, sizeof(uint32_t), 1, f);

    // write link info
    const uint32_t num_links = static_cast<uint32_t>(link_data_list.size());
    fwrite(&num_links, sizeof(uint32_t), 1, f);

    // links start at offset uint32_t (magic) + uint32_t (num_links) + N+1 byte offsets
    Fileoffset byte_offset =
        sizeof(uint32_t) + sizeof(uint32_t) + (num_links + 1) * sizeof(Fileoffset);
    for (const auto &data : link_data_list) {
        fwrite(&byte_offset, sizeof(Fileoffset), 1, f);
        byte_offset += data.encodingSize();
    }
    fwrite(&byte_offset, sizeof(Fileoffset), 1, f);
    char buf[2048];
    for (const auto &data : link_data_list) {
        uint32_t written = data.write(buf, buf + sizeof(buf));
        assert(written > 0); // only ever 0 if 2048 not enoug space
        fwrite(buf, 1, written, f);
    }

    // write dictionary info
    fwrite(&num_tokens, sizeof(std::size_t), 1, f);
    size_t unique_tokens = inverted_word_index.GetUniqueKeys();
    fwrite(&unique_tokens, sizeof(std::size_t), 1, f);

    long offset =
        ftell(f); // returns the current byte pos which GenericHashFile will use to write the blob
    fclose(f);

    inverted_word_index.Optimize();

    Self::GenericHashFile dictionary_writer(filepath.cstr(), &inverted_word_index,
                                            PostingListSerializer, static_cast<size_t>(offset));

    // make MAGIC_NUM the committing write
    FILE *commit = fopen(filepath.cstr(), "r+b");
    if (!commit) {
        throw std::runtime_error(("Failed to open file for commit: " + filepath).cstr());
    }
    fwrite(&MAGIC_NUM, sizeof(uint32_t), 1, commit);
    fclose(commit);

    // reset for the next chunk
    num_tokens = 0;
    link_data_list.clear();
    inverted_word_index.clear();
}