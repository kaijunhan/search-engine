#include "indexer.h"
#include "Common.h"
#include "GenericHashBlob.h"
#include "HashTable.h"
#include "StringLib.h"
#include "index_types.h"
#include "types.h"
#include <cstdint>
#include <cstdio>

IndexChunkWriter::IndexChunkWriter(uint32_t expected_num_links_per_chunk)
    : num_tokens(0), indexed_links(),
      inverted_word_index([](const Self::string &a, const Self::string &b) { return a == b; },
                          [](const Self::string &key) { return strHash(key); },
                          expected_num_links_per_chunk),
      word_freq_counter([](const Self::string &a, const Self::string &b) { return a == b; },
                        [](const Self::string &key) { return strHash(key); },
                        average_num_words_per_page) {};

bool IndexChunkWriter::insert(HtmlParser &&parsed_object, DiscoveredLink &&discovered_link) {
    if (parsed_object.titleWords.size() > UINT16_MAX) {
        return false;
    }
    // we use 0-index for doc_num
    const DocumentNumber doc_num = static_cast<DocumentNumber>(indexed_links.size());

    uint16_t num_special_chars_in_title = 0;
    // we order titles then regular words
    for (auto &title_word : parsed_object.titleWords) {
        for (const auto c : title_word) {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ')) {
                ++num_special_chars_in_title;
            }
        }
        // back decorate with Title token
        title_word.pushBack(static_cast<char>(TokenType::Title));
        inverted_word_index[title_word].insertPost(num_tokens++, doc_num);
        word_freq_counter[title_word]++;
    }
    for (const auto &word : parsed_object.words) {
        inverted_word_index[word].insertPost(num_tokens++, doc_num);
        word_freq_counter[word]++;
    }

    // we incr to keep doc end as its own token for phrase ISR to work
    doc_ends.insertDocEnd(num_tokens++, doc_num);

    const auto num_words = parsed_object.titleWords.size() + parsed_object.words.size();

    IndexedLink indexed_link = {
        .data =
            StaticRankingData{
                .dist_from_seed = discovered_link.data.dist_from_seed,
                .has_robots_file = false,  // TODO: how to figure this out?
                .has_sitemap_file = false, // TODO: same as above
                .title_words_len = static_cast<uint16_t>(parsed_object.titleWords.size()),
                .num_special_chars_in_title = num_special_chars_in_title,
                .HTML_to_words_ratio =
                    static_cast<float>(parsed_object.original_html_size) / num_words,
                .unique_to_total_words_ratio =
                    (static_cast<float>(word_freq_counter.size()) / num_words),
            },
        .link = std::move(discovered_link.link),
    };
    indexed_links.pushBack(indexed_link);

    // reset for next runs
    word_freq_counter.Optimize();
    word_freq_counter.clear();

    return true;
}

void IndexChunkWriter::write(const Self::string &filepath) {
    FILE *f = fopen(filepath.cstr(), "wb"); // "wb" = write binary
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    const static uint32_t placeholder = 0;
    fwrite(&placeholder, sizeof(uint32_t), 1, f);

    // write link info
    const uint32_t num_links = static_cast<uint32_t>(indexed_links.size());
    fwrite(&num_links, sizeof(uint32_t), 1, f);

    // links start at offset uint32_t (magic) + uint32_t (num_links) + N+1 byte offsets
    Fileoffset byte_offset =
        sizeof(uint32_t) + sizeof(uint32_t) + (num_links + 1) * sizeof(Fileoffset);
    for (const auto &data : indexed_links) {
        fwrite(&byte_offset, sizeof(Fileoffset), 1, f);
        byte_offset += data.encodingSize();
    }
    fwrite(&byte_offset, sizeof(Fileoffset), 1, f);
    char buf[2048];
    for (const auto &data : indexed_links) {
        uint32_t written = data.write(buf, buf + sizeof(buf));
        assert(written > 0); // only ever 0 if 2048 not enoug space
        fwrite(buf, 1, written, f);
    }

    // write dictionary info
    DictionaryDiskHeader header{
        .num_tokens = num_tokens,
        .num_unique_tokens = inverted_word_index.GetUniqueKeys(),
        .end_doc_posting_list_bytes = doc_ends.bytesRequired(),
    };
    fwrite(&header, sizeof(DictionaryDiskHeader), 1, f);

    // write doc end posting list
    doc_ends.writeTo(f);

    // returns the current byte pos which GenericHashFile will use to write the blob
    long offset = ftell(f);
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
    indexed_links.clear();
    inverted_word_index.clear();
}