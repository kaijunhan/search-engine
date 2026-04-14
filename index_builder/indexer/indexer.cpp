#include "indexer.h"
#include "Common.h"
#include "GenericHashBlob.h"
#include "HashTable.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "hashset.h"
#include "index_types.h"
#include "link_payload.h"
#include "parsed_html_data.h"
#include "types.h"
#include <cmath>
#include <cstdint>
#include <cstdio>

IndexChunkWriter::IndexChunkWriter(uint32_t expected_num_links_per_chunk)
    : num_tokens(0), doc_ends(), indexed_links(),
      accumulated_data([](const Self::string &a, const Self::string &b) { return a == b; },
                       [](const Self::string &key) { return strHash(key); },
                       expected_num_links_per_chunk * hashtable_load_factor),
      anchor_text_check(
          [](uint64_t a, uint64_t b) { return a == b; }, [](uint64_t key) { return key; },
          expected_num_links_per_chunk * average_outgoing_links_per_page * hashtable_load_factor),
      inverted_word_index([](const Self::string &a, const Self::string &b) { return a == b; },
                          [](const Self::string &key) { return strHash(key); },
                          expected_num_links_per_chunk * average_num_unique_words_per_page *
                              hashtable_load_factor) {};

IndexChunkWriter::~IndexChunkWriter() {}

bool IndexChunkWriter::insert(const ParsedHTMLDataView &parsed_object, IndexedLink &&link_info) {
    // we use 0-index for doc_num
    const DocumentNumber doc_num = static_cast<DocumentNumber>(indexed_links.size());

    // creates a copy of link and pushes it into indexed_links vector
    indexed_links.pushBack(link_info.link);
    const auto &curr_link = indexed_links.back();

    // get the number of words
    const auto num_words = parsed_object.titleWords.size() + parsed_object.words.size();

    // to count num unique within this doc
    const auto keys_before = inverted_word_index.GetUniqueKeys();

    // we order titles then regular words
    for (auto &title_word : parsed_object.titleWords) {
        // back decorate with Title token
        inverted_word_index[title_word + title_token].insertPost(num_tokens++, doc_num);
    }
    for (const auto &word : parsed_object.words) {
        inverted_word_index[word].insertPost(num_tokens++, doc_num);
    }
    const auto keys_after = inverted_word_index.GetUniqueKeys();
    assert(keys_after >= keys_before);

    // we incr to keep doc end as its own token for phrase ISR to work
    doc_ends.insertDocEnd(num_tokens++, doc_num);

    auto &entry = accumulated_data[curr_link];

    // Create StaticRankingData for this page and store into accumulated_data
    const uint32_t preserved_incoming = entry.static_ranking.num_incoming_links;
    entry.static_ranking = std::move(link_info.data);
    entry.static_ranking.num_incoming_links = preserved_incoming;

    // copy the title and description vectors - we cannot std::move because titlewords and
    // description are string views and disk queue viewer will be destructed thereby rendering the
    // string view invalid
    entry.title.reserve(parsed_object.titleWords.size());
    for (const auto &sv : parsed_object.titleWords) {
        entry.title.pushBack(Self::string(sv));
    }

    entry.description.reserve(parsed_object.description.size());
    for (const auto &sv : parsed_object.description) {
        entry.description.pushBack(Self::string(sv));
    }

    for (const auto &link : parsed_object.links) {
        // NOTE: we force a full https:// view since we hash full links
        addAnchorText(LinkCodec::read(link.URL.data(), link.URL.size()), link_info.link,
                      link.anchorText);
    }

    return true;
}

bool IndexChunkWriter::addAnchorText(const Self::string &to_url, const Self::string &from_url,
                                     const Self::vector<Self::string_view> &text) {
    auto key = strHash(from_url, to_url); // hash the concatenated string value
    if (anchor_text_check.contains(key)) {
        return false;
    }
    anchor_text_check.insert(key);
    // NOTE: this should be the only time ICW modifies static_ranking
    accumulated_data[to_url].static_ranking.num_incoming_links++;
    auto &anchors = accumulated_data[to_url].anchor_phrases;
    auto anchor_phrase = joinWithNull(text);
    anchors[anchor_phrase]++;
    return true;
}

void IndexChunkWriter::write(const Self::string &folder) {
    writeRegularDictionary(folder);
    writeAnchorDictionary(folder);
    // NOTE: write anchor before links, links is committing and changes internal state
    writeLinks(folder);
}

void IndexChunkWriter::writeLinks(const Self::string &folder) {
    const auto filepath = folder + "/" + links_filename;
    FILE *f = fopen(filepath.cstr(), "wb");
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    const static uint32_t placeholder = 0;
    fwrite(&placeholder, sizeof(uint32_t), 1, f);

    const uint32_t num_links = static_cast<uint32_t>(indexed_links.size());
    fwrite(&num_links, sizeof(uint32_t), 1, f);

    auto strVecSize = [](const Self::vector<Self::string> &vec) {
        uint32_t size = sizeof(uint8_t); // count field
        for (const auto &w : vec) {
            // [uint8_t len][uint8_t w.data()]
            size += sizeof(uint8_t) + static_cast<uint8_t>(w.size());
        }
        return size;
    };

    // write N offsets, ensuring next entry is alignof(StaticRankingData) == 4
    static_assert(alignof(StaticRankingData) == 4);
    LinkRange byte_offset{
        .start = static_cast<Fileoffset>(sizeof(uint32_t) + sizeof(uint32_t) +
                                         (num_links * sizeof(LinkRange))),
        .end = 0,
    };
    // starts 4B aligned alrdy
    assert(byte_offset.start % alignof(StaticRankingData) == 0);

    struct WriteEntry {
        uint8_t padding;
        IndexedLink link;
        Self::vector<Self::string> title;
        Self::vector<Self::string> description;
    };

    Self::vector<WriteEntry> write_entries;
    write_entries.reserve(indexed_links.size());

    for (auto &link : indexed_links) {
        // create an updated write entry
        auto &data = accumulated_data[link];
        WriteEntry entry = {
            .padding = 0, // compute later
            .link = {std::move(data.static_ranking), std::move(link)},
            .title = std::move(data.title),
            .description = std::move(data.description),
        };
        const auto link_encoding_size = entry.link.encodingSize();
        byte_offset.end = byte_offset.start + link_encoding_size;
        // write offset
        fwrite(&byte_offset, sizeof(LinkRange), 1, f);
        // compute next start offset, accounting for padding
        uint32_t record_size =
            link_encoding_size + strVecSize(entry.title) + strVecSize(entry.description);
        uint32_t padded_size = align<alignof(StaticRankingData)>(record_size);
        // store to write later
        entry.padding = static_cast<uint8_t>(padded_size - record_size);
        write_entries.pushBack(std::move(entry));
        byte_offset.start += padded_size;
    }

    // write entries
    auto writeStrVec = [&](const Self::vector<Self::string> &vec) {
        assert(vec.size() <= UINT8_MAX);
        const uint8_t count = static_cast<uint8_t>(vec.size());
        fwrite(&count, sizeof(uint8_t), 1, f);
        for (const auto &w : vec) {
            const uint8_t word_len = static_cast<uint8_t>(w.size());
            fwrite(&word_len, sizeof(uint8_t), 1, f);
            fwrite(w.data(), sizeof(char), word_len, f);
        }
    };
    char buf[256];               // all link data should fit in 256 len
    char padding_bytes[4] = {0}; // null-terminated padding
    for (const auto &[padding, indexed_link, title, desc] : write_entries) {
        auto written = indexed_link.write(buf, buf + sizeof(buf));
        assert(written > 0);
        // write link itself
        fwrite(buf, sizeof(char), written, f);
        // write title/desc
        writeStrVec(title);
        writeStrVec(desc);
        // pad for next entry
        fwrite(padding_bytes, sizeof(uint8_t), padding, f);
    }
    fclose(f);
    // commit with magic
    FILE *commit = fopen(filepath.cstr(), "r+b");
    if (!commit) {
        throw std::runtime_error(("Failed to open file for commit: " + filepath).cstr());
    }
    fwrite(&MAGIC_NUM, sizeof(uint32_t), 1, commit);
    fclose(commit);
}

void IndexChunkWriter::writeRegularDictionary(const Self::string &folder) {
    const auto filepath = folder + "/" + dictionary_filename;

    FILE *f = fopen(filepath.cstr(), "wb"); // "wb" = write binary
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    DictionaryDiskHeader header{
        .num_tokens = num_tokens,
        .num_unique_tokens = inverted_word_index.GetUniqueKeys(),
        .doc_end_posting_list_bytes = doc_ends.bytesRequired(),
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
}

void IndexChunkWriter::writeAnchorDictionary(const Self::string &folder) {
    const auto filepath = folder + "/" + anchor_filename;

    FILE *f = fopen(filepath.cstr(), "wb"); // "wb" = write binary
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + filepath).cstr());
    }

    Self::HashTable<Self::string, AnchorTextPostingList> anchor_index(
        [](const Self::string &a, const Self::string &b) { return a == b; },
        [](const Self::string &key) { return strHash(key); },
        indexed_links.size() * average_anchors_per_link * hashtable_load_factor);

    size_t anchor_tokens = 0;
    DocumentNumber curr_doc = 0;
    auto anchor_doc_end = AnchorDocEndPostingList();
    auto doc_end_positions = doc_ends.getPosts();
    // each document has a doc end position
    assert(doc_end_positions.size() == indexed_links.size());
    WordPosition doc_end_position = 0;
    for (int i = 0; i < indexed_links.size(); ++i) {
        const auto &link = indexed_links[i];
        auto data = accumulated_data.Find(link);
        assert(data != nullptr);
        auto &hashtable = data->value.anchor_phrases;
        for (auto it = hashtable.begin(); it != hashtable.end(); ++it) {
            auto words = splitByNull(it->key);
            for (const auto &word : words) {
                anchor_index[word + anchor_token].insertPost(
                    anchor_tokens++, static_cast<uint8_t>(std::log2(it->value)));
            }
            ++anchor_tokens; // NOTE: we keep this to distinguish between phrase i and phrase i + 1
        }
        doc_end_position += doc_end_positions[i].delta;
        anchor_doc_end.insertDocEnd(anchor_tokens++, curr_doc++, doc_end_position);
    }
    // anchor_index and anchor_doc_end should be good now
    AnchorDictionaryDiskHeader header{
        .doc_end_posting_list_bytes = anchor_doc_end.bytesRequired(),
    };

    fwrite(&header, sizeof(AnchorDictionaryDiskHeader), 1, f);

    // write anchor doc end posting list
    anchor_doc_end.writeTo(f);

    // returns the current byte pos which GenericHashFile will use to write the blob
    long offset = ftell(f);
    fclose(f);

    anchor_index.Optimize();

    Self::GenericHashFile dictionary_writer(filepath.cstr(), &anchor_index,
                                            AnchorTextPostingListSerializer,
                                            static_cast<size_t>(offset));
}