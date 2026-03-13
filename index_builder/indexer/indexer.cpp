#include "indexer.h"
#include "Common.h"
#include "HashBlob.h"
#include "HashTable.h"
#include "types.h"
#include <cstdint>
#include <cstdio>

void IndexChunkWriter::insert(HtmlParser &&parsed_object, LinkData &&data) {
    link_data_list.push_back(data);
    const DocumentNumber doc_num = static_cast<DocumentNumber>(link_data_list.size());
    // we order titles then regular words
    for (auto &title_word : parsed_object.titleWords) {
        // back decorate with Title token
        title_word.push_back(static_cast<char>(TokenType::Title));
        inverted_word_index[title_word].insertPost(num_tokens++, doc_num);
    }
    for (const auto &word : parsed_object.words) {
        inverted_word_index[word].insertPost(num_tokens++, doc_num);
    }
}

void IndexChunkWriter::write(const std::string &filepath) {
    FILE *f = fopen(filepath.c_str(), "wb"); // "wb" = write binary
    if (!f) {
        throw std::runtime_error("Failed to open file: " + filepath);
    }

    fwrite(&MAGIC_NUM, sizeof(uint32_t), 1, f);

    // write link info
    const uint32_t num_links = static_cast<uint32_t>(link_data_list.size());
    fwrite(&num_links, sizeof(uint32_t), 1, f);

    Fileoffset byte_offset = (num_links + 1) * sizeof(Fileoffset);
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
    // TODO: add size func and write out inverted_word_index
    // fwrite(&inverted_word_index.size(), sizeof(std::size_t), 1, f);

    fclose(f);
}