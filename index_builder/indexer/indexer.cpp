#include "indexer.h"
#include "Common.h"
#include "GenericHashBlob.h"
#include "HashTable.h"
#include "hashset.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "index_types.h"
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
      num_links_to_page([](const Self::string &a, const Self::string &b) { return a == b; },
                        [](const Self::string &key) { return strHash(key); },
                        expected_num_links_per_chunk * average_outgoing_links_per_page *
                            hashtable_load_factor),
      inverted_word_index([](const Self::string &a, const Self::string &b) { return a == b; },
                          [](const Self::string &key) { return strHash(key); },
                          expected_num_links_per_chunk * average_num_unique_words_per_page *
                              hashtable_load_factor) {};

IndexChunkWriter::~IndexChunkWriter() {}

bool IndexChunkWriter::insert(ParsedHTMLDataView &&parsed_object) {
    // creates a copy of link and pushes it into indexed_links vector
    indexed_links.pushBack(parsed_object.data.getLink()); // uses full url since writeLinks expects full URL
    const auto& curr_link = indexed_links.back(); 

    // get the number of words
    const auto num_words = parsed_object.titleWords.size() + parsed_object.words.size();

    // we use 0-index for doc_num
    const DocumentNumber doc_num = static_cast<DocumentNumber>(indexed_links.size());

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
    entry.static_ranking.packed = parsed_object.data.data->packed;
    // Title/description lengths come directly from the parsed page.
    entry.static_ranking.title_length = static_cast<uint8_t>(parsed_object.titleWords.size());
    entry.static_ranking.desc_length = static_cast<uint8_t>(parsed_object.description.size());
    // Outgoing links are known from the parsed page.
    entry.static_ranking.num_outgoing_links = static_cast<uint16_t>(parsed_object.links.size());
    
    // calculate the floats 
    const uint32_t body_words = static_cast<uint32_t>(parsed_object.words.size());
    const uint32_t title_words = static_cast<uint32_t>(parsed_object.titleWords.size());
    const uint32_t total_words = body_words + title_words;
    if (total_words > 0) {
        Self::HashSet<Self::string_view> unique_words(
        [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
        [](const Self::string_view &key) { return strHash(key); }, 2048);
        
        for (const auto &word : parsed_object.titleWords) {
            unique_words.insert(word);
        }
        for (const auto &word : parsed_object.words) {
            unique_words.insert(word);
        }
        // update unique_to_total_words_ratio
        entry.static_ranking.unique_to_total_words_ratio =
            static_cast<float>(unique_words.size()) / static_cast<float>(total_words);
    } else {
        entry.static_ranking.unique_to_total_words_ratio = 0.0f;
    }

    //TODO: calculate two_shingle_score, three_shingle_score and HTML_to_words ratio

    // copy the title and description vectors - we cannot std::move because titlewords and description
    // are string views and disk queue viewer will be destructed thereby rendering the string view
    // invalid
    entry.title.reserve(parsed_object.titleWords.size());
    for (const auto &sv : parsed_object.titleWords) {
        entry.title.pushBack(Self::string(sv));
    }

    entry.description.reserve(parsed_object.description.size());
    for (const auto &sv : parsed_object.description) {
        entry.description.pushBack(Self::string(sv));
    }

    return true;
}

bool IndexChunkWriter::addAnchorText(const LinkView &to, const Self::string_view &from) {
    auto key = strHash(from, to.URL); // hash the concatenated string value
    if (anchor_text_check.contains(key)) {
        return false;
    }
    anchor_text_check.insert(key);
    accumulated_data[to.URL].static_ranking.num_incoming_links++;
    auto &anchors = accumulated_data[to.URL].anchor_phrases;
    auto anchor_phrase = joinWithNull(to.anchorText);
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

    // write N+1 offsets
    Fileoffset byte_offset =
        sizeof(uint32_t) + sizeof(uint32_t) + (num_links + 1) * sizeof(Fileoffset);
    Self::vector<IndexedLink> indexed_links_to_write;
    indexed_links_to_write.reserve(indexed_links.size());
    for (auto &link : indexed_links) {
        auto &data = accumulated_data[link];
        // update static ranking data before writing out to disk
        data.static_ranking.num_incoming_links = num_links_to_page[link];
        fwrite(&byte_offset, sizeof(Fileoffset), 1, f);
        indexed_links_to_write.emplaceBack(std::move(data.static_ranking), std::move(link));
        byte_offset += sizeof(uint16_t) + indexed_links_to_write.back().encodingSize() +
                       strVecSize(data.title) + strVecSize(data.description);
    }
    fwrite(&byte_offset, sizeof(Fileoffset), 1, f);

    // write entries
    auto writeStrVec = [&](const Self::vector<Self::string> &vec) {
        assert(vec.size() < UINT8_MAX);
        const uint8_t count = static_cast<uint8_t>(vec.size());
        fwrite(&count, sizeof(uint8_t), 1, f);
        for (const auto &w : vec) {
            const uint8_t word_len = static_cast<uint8_t>(w.size());
            fwrite(&word_len, sizeof(uint8_t), 1, f);
            fwrite(w.data(), sizeof(char), word_len, f);
        }
    };
    char buf[2048];
    for (size_t i = 0; i < indexed_links_to_write.size(); ++i) {
        auto &link_data = indexed_links_to_write[i];
        const uint16_t size = link_data.encodingSize();
        fwrite(&size, sizeof(uint16_t), 1, f);
        uint16_t written = link_data.write(buf, buf + sizeof(buf));
        assert(written > 0);
        fwrite(buf, sizeof(char), written, f);
        writeStrVec(accumulated_data[link_data.link].title);
        writeStrVec(accumulated_data[link_data.link].description);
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
    auto anchor_doc_end = DocEndPostingList();
    for (const auto &link : indexed_links) {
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
        anchor_doc_end.insertDocEnd(anchor_tokens++, curr_doc++);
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