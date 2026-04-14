#include "indexer.h"
#include "Common.h"
#include "GenericHashBlob.h"
#include "HashTable.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "config.h"
#include "hashset.h"
#include "index_types.h"
#include "link_payload.h"
#include "parsed_html_data.h"
#include "types.h"
#include "weights.h"
#include <cmath>
#include <cstdint>
#include <cstdio>

IndexChunkWriter::IndexChunkWriter(uint32_t expected_num_links_per_chunk, uint32_t min_words)
    : min_words_in_html(min_words), num_tokens(0), doc_ends(), indexed_links(),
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
    // validate all content before we consider committing -> ensure we dont end up in half mutated
    // states
    docs_total.fetch_add(1, std::memory_order_relaxed);
    thread_local Self::vector<Self::string> title_scratch;
    thread_local Self::vector<Self::string> body_scratch;
    thread_local Self::vector<Self::string> desc_scratch;
    title_scratch.clear();
    body_scratch.clear();
    desc_scratch.clear();

    // validate + collect and return early if no valid words
    for (auto &w : parsed_object.titleWords) {
        auto clean = safeCreate(w);
        if (clean.empty()) { // we are stricter in the title, no ban words, no misparsed things
            docs_rejected.fetch_add(1, std::memory_order_relaxed);
            SPDLOG_DEBUG(
                "[insert] rejecting link [{}] title_words={} body_words={} first_title=[{}]",
                Self::string(link_info.link).cstr(), parsed_object.titleWords.size(),
                parsed_object.words.size(),
                parsed_object.titleWords.size() > 0
                    ? Self::string(parsed_object.titleWords[0]).cstr()
                    : "");
            return false; // we rejct the whole doc if title is invalid
        }
        title_scratch.pushBack(std::move(clean));
    }

    if (title_scratch.empty()) {
        docs_rejected.fetch_add(1, std::memory_order_relaxed);
        SPDLOG_DEBUG("[insert] rejecting link [{}] title_words={} body_words={} first_title=[{}]",
                     Self::string(link_info.link).cstr(), parsed_object.titleWords.size(),
                     parsed_object.words.size(),
                     parsed_object.titleWords.size() > 0
                         ? Self::string(parsed_object.titleWords[0]).cstr()
                         : "");
        return false;
    }

    for (const auto &w : parsed_object.words) {
        auto clean = safeCreate(w);
        if (clean.empty()) {
            continue;
        }
        body_scratch.pushBack(std::move(clean));
    }
    if (body_scratch.empty() || body_scratch.size() + title_scratch.size() < min_words_in_html) {
        docs_rejected.fetch_add(1, std::memory_order_relaxed);
        SPDLOG_DEBUG("[insert] rejecting link [{}] title_words={} body_words={} first_title=[{}]",
                     Self::string(link_info.link).cstr(), parsed_object.titleWords.size(),
                     parsed_object.words.size(),
                     parsed_object.titleWords.size() > 0
                         ? Self::string(parsed_object.titleWords[0]).cstr()
                         : "");
        return false;
    }

    for (const auto &w : parsed_object.description) {
        auto clean = safeCreate(w);
        if (clean.empty()) {
            desc_scratch.pushBack("...");
            continue;
        }
        desc_scratch.pushBack(std::move(clean));
    }

    // we use 0-index for doc_num
    const DocumentNumber doc_num = static_cast<DocumentNumber>(indexed_links.size());
    const auto &curr_link = link_info.link;
    auto &entry = accumulated_data[curr_link];

    entry.title.reserve(title_scratch.size());
    for (auto &word : title_scratch) {
        inverted_word_index[word + title_token].insertPost(num_tokens++, doc_num);
        entry.title.pushBack(std::move(word));
        if (banned_words_parser.restricted_words.contains(strHash(word))) {
            link_info.data.banned_freq++;
        }
    }

    for (auto &word : body_scratch) {
        if (word == "cottage") {
            SPDLOG_INFO("WRITER cottage body pos={} doc={} url={}", num_tokens, doc_num,
                        link_info.link.cstr());
        }
        inverted_word_index[word].insertPost(num_tokens++, doc_num);
        if (banned_words_parser.restricted_words.contains(strHash(word))) {
            link_info.data.banned_freq++;
        }
    }

    entry.description.reserve(desc_scratch.size());
    for (auto &word : desc_scratch) {
        entry.description.pushBack(std::move(word));
        if (banned_words_parser.restricted_words.contains(strHash(word))) {
            link_info.data.banned_freq++;
        }
    }

    // we incr to keep doc end as its own token for phrase ISR to work
    doc_ends.insertDocEnd(num_tokens++, doc_num);

    // update StaticRankingData for this page in accumulated_data
    const uint32_t preserved_incoming = entry.static_ranking.num_incoming_links;
    const uint16_t preserved_banned_freq = entry.static_ranking.banned_freq;
    entry.static_ranking = std::move(link_info.data);
    entry.static_ranking.num_incoming_links = preserved_incoming;
    entry.static_ranking.banned_freq += preserved_banned_freq;

    for (const auto &link : parsed_object.links) {
        // NOTE: we force a full https:// view since we hash full links
        addAnchorText(LinkCodec::read(link.URL.data(), link.URL.size()), curr_link,
                      link.anchorText);
    }

    indexed_links.pushBack(std::move(link_info.link));

    return true;
}

bool IndexChunkWriter::addAnchorText(const Self::string &to_url, const Self::string &from_url,
                                     const Self::vector<Self::string_view> &text) {
    auto key = strHash(from_url, to_url); // hash the concatenated string value
    if (anchor_text_check.contains(key)) {
        return false;
    }
    auto anchor_phrase = safeJoinWithNull(text);
    if (anchor_phrase.empty()) {
        return false;
    }
    // NOTE: its hard to drop banned words in achor, so we increase by a huge amount
    for (auto t : text) {
        auto clean = safeCreate(t);
        const auto hash = strHash(clean);
        if (banned_words_parser.banned_words.contains(hash)) {
            accumulated_data[to_url].static_ranking.banned_freq += 50;
        } else if (banned_words_parser.restricted_words.contains(hash)) {
            accumulated_data[to_url].static_ranking.banned_freq++;
        }
    }
    SPDLOG_DEBUG("addAnchorText accepted to={} from={}", to_url.cstr(), from_url.cstr());
    anchor_text_check.insert(key);
    accumulated_data[to_url].static_ranking.num_incoming_links++;
    auto &anchors = accumulated_data[to_url].anchor_phrases;
    anchors[anchor_phrase]++;
    return true;
}

void IndexChunkWriter::write(const Self::string &folder) {
    writeRegularDictionary(folder);
    writeAnchorDictionary(folder);
    // NOTE: write anchor before links, links is committing and changes internal state
    writeLinks(folder);
    logSafeCreateStats();
    logDocsRejectedStats();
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