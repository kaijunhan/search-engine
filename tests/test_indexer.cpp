#include "GenericHashBlob.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "checkpoint_manager.h"
#include "config.h"
#include "disk_queue_viewer.h"
#include "index_config.h"
#include "index_threads.h"
#include "index_types.h"
#include "indexer.h"
#include "link_data.h"
#include "lock.h"
#include "parsed_html_data.h"
#include "types.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cxxopts.hpp>
#include <filesystem>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
    constexpr const char *kAnsiGreen = "\033[32m";
    constexpr const char *kAnsiReset = "\033[0m";
    constexpr const char *kAnsiRed = "\033[31m";

    Self::string appendTokenSuffix(const Self::string_view &word, TokenType token_type) {
        Self::string token(word.data(), word.size());
        token += static_cast<char>(token_type);
        return token;
    }

    Self::string joinWithNull(const Self::vector<Self::string_view> &words) {
        Self::string key;
        for (size_t i = 0; i < words.size(); ++i) {
            if (i > 0) {
                key += '\0';
            }
            key.append(words[i].data(), words[i].size());
        }
        return key;
    }

    std::string toStdString(const Self::string &value) { return std::string(value.cstr()); }
} // namespace

/**
    TODO: test dict.dat with hash blob
    check crawler folder for expected parsedhtmldata (storage/test/crawler) result - hash blob will
   serialize the number of words for an index chunk - an index chunk we can specify number of links
    what we could do is write a program that literally counts the number of words with like
   std::unordered_map and compare that against dict.dat so we can read from the same folder path and
   then just loop through the parsedhtmldata but then we would need to copy some code from
   index_threads (eg. disk queue viewer stuff)
*/

struct TestConfig {
    uint8_t bucket_id = 0;
    uint32_t expected_num_links_in_chunk = 2;
    Self::string read_folder;
    Self::string write_folder;

    TestConfig(const Self::string &rf, const Self::string &wf, uint32_t num_links) {
        read_folder = rf;
        write_folder = wf;
        expected_num_links_in_chunk = num_links;
    }

    void printTestConfig() {
        std::cout << "Configuration { " << std::endl;
        std::cout << "    bucket id: " << static_cast<uint32_t>(bucket_id) << std::endl
                  << "    expected_num_links_in_chunk: " << expected_num_links_in_chunk
                  << std::endl;
        std::cout << "};" << std::endl;
    }
};

class Test {
  public:
    Test(TestConfig &config) : config(config) { config.printTestConfig(); }

    void run() {
        std::cout << "** REMEMBER FOR THIS TEST TO RUN WE NEED TO RUN INDEXER WITH 1 <= "
                     "num_index_threads <= (number of crawler buckets == 5) and each thread needs "
                     "to push into one tier **"
                  << std::endl;

        const std::vector<BucketChunkTestCase> test_cases = {
            {0, "S_tier"}, {1, "A_tier"}, {2, "B_tier"}, {3, "C_tier"}, {4, "D_tier"},
        };

        for (const auto &test_case : test_cases) {
            testOneBucketOneChunk(test_case);
        }

        std::cout << kAnsiGreen << "!!! ALL TESTS PASSED!!!" << kAnsiReset << std::endl;
    }

  private:
    struct ExpectedDictionaryState {
        std::unordered_map<std::string, Self::vector<uint32_t>> posting_list;
        std::unordered_map<std::string, uint32_t> doc_occurrences;
        std::unordered_map<std::string, uint32_t> last_doc_seen;
        std::unordered_map<std::string, uint32_t> last_pos_seen;
    };

    struct ExpectedAnchorPostingState {
        Self::vector<uint32_t> deltas;
        Self::vector<uint8_t> log_counts;
        uint32_t last_pos_seen = 0;
        bool has_last_pos_seen = false;
    };

    struct ExpectedLinkEntry {
        Self::string link;
        StaticRankingData static_ranking{};
        Self::vector<Self::string> title_words;
        Self::vector<Self::string> description_words;
    };

    struct ParsedLinkEntry {
        IndexedLink link;
        Self::vector<Self::string> title_words;
        Self::vector<Self::string> description_words;
    };

    struct ExpectedAccumulatedLinkData {
        static constexpr uint32_t expected_anchor_phrases_per_link = 16;

        Self::HashTable<Self::string, uint32_t> anchor_phrases;
        Self::vector<Self::string> title;
        Self::vector<Self::string> description;
        StaticRankingData static_ranking;

        ExpectedAccumulatedLinkData()
            : anchor_phrases([](const Self::string &a, const Self::string &b) { return a == b; },
                             [](const Self::string &key) { return strHash(key); },
                             expected_anchor_phrases_per_link),
              title(), description(), static_ranking() {}
    };

    struct ExpectedChunkState {
        ExpectedDictionaryState dictionary;
        std::unordered_map<std::string, ExpectedAnchorPostingState> anchor_posting_list;
        Self::vector<DocEndPost> anchor_doc_ends;
        Self::vector<ExpectedLinkEntry> links;
        Self::vector<Self::string> bloom_links;
        std::array<BucketIndexNums, num_disc_buckets> read_indices{};
    };

    struct BucketChunkTestCase {
        uint8_t bucket_id;
        Self::string tier_name;
    };

    void testOneBucketOneChunk(const BucketChunkTestCase &test_case) {
        std::cout << "======== RUNNING testOneBucketOneChunk for bucket id: "
                  << std::to_string(test_case.bucket_id) << "========" << std::endl;

        config.bucket_id = test_case.bucket_id;
        config.printTestConfig();
        ExpectedChunkState expected_state;
        buildExpectedChunkState(expected_state);

        verifyLinksFile(test_case, expected_state);
        std::cout << "[testOneBucketOneChunk] verified links.dat!" << std::endl;
        verifyBloomFile(test_case, expected_state);
        std::cout << "[testOneBucketOneChunk] verified bloom.dat!" << std::endl;
        verifyReadIndicesFile(test_case, expected_state);
        std::cout << "[testOneBucketOneChunk] verified read_indices.dat!" << std::endl;
        verifyDictionaryFile(test_case, expected_state.dictionary);
        std::cout << "[testOneBucketOneChunk] verified dict.dat!" << std::endl;
        verifyAnchorDictionaryFile(test_case, expected_state);
        std::cout << "[testOneBucketOneChunk] verified anchor_text.dat!" << std::endl;

        std::cout << kAnsiGreen << "testOneBucketOneChunk passed for bucket id: "
                  << std::to_string(test_case.bucket_id) << "!" << kAnsiReset << std::endl
                  << std::endl;
    }

    const Self::string testGetDictFilePath(const Self::string &write_folder, Self::string tier_name,
                                           uint16_t chunk_num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "/%u/dict.dat", chunk_num);
        return write_folder + "/" + tier_name + buf;
    }

    const Self::string testGetAnchorDictFilePath(const Self::string &write_folder,
                                                 Self::string tier_name, uint16_t chunk_num) {
        char buf[40];
        snprintf(buf, sizeof(buf), "/%u/anchor_dict.dat", chunk_num);
        return write_folder + "/" + tier_name + buf;
    }

    const Self::string testGetLinksFilePath(const Self::string &write_folder,
                                            Self::string tier_name, uint16_t chunk_num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "/%u/links.dat", chunk_num);
        return write_folder + "/" + tier_name + buf;
    }

    const Self::string testGetBloomFilePath(const Self::string &write_folder,
                                            Self::string tier_name, uint16_t chunk_num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "/%u/bloom.dat", chunk_num);
        return write_folder + "/" + tier_name + buf;
    }

    const Self::string testGetReadIndicesFilePath(const Self::string &write_folder,
                                                  Self::string tier_name, uint16_t chunk_num) {
        char buf[40];
        snprintf(buf, sizeof(buf), "/%u/read_indices.dat", chunk_num);
        return write_folder + "/" + tier_name + buf;
    }

    const Self::string testGetBucketFilePath(const Self::string &read_folder, uint8_t bucket_id,
                                             uint16_t file_num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u/pages/chunk_%07u.dat", bucket_id, file_num);
        return read_folder + "/bucket_" + buf;
    }

    void testInsertPost(ExpectedDictionaryState &expected_state, uint32_t pos, uint32_t doc_num,
                        const std::string &word) {
        auto &posts = expected_state.posting_list[word];
        auto [pos_it, inserted_pos] = expected_state.last_pos_seen.emplace(word, pos);
        const uint32_t delta = inserted_pos ? pos : (pos - pos_it->second);
        assert(delta <= UINT32_MAX);
        posts.pushBack(delta);
        pos_it->second = pos;

        auto [it, inserted] = expected_state.last_doc_seen.emplace(word, doc_num);
        if (inserted || it->second != doc_num) {
            expected_state.doc_occurrences[word]++;
            it->second = doc_num;
        }
    }

    void testInsertAnchorPost(ExpectedChunkState &expected_state, uint32_t pos, uint8_t log_count,
                              const std::string &word) {
        auto &posts = expected_state.anchor_posting_list[word];
        const uint32_t delta = posts.has_last_pos_seen ? (pos - posts.last_pos_seen) : pos;
        assert(delta <= UINT32_MAX);
        posts.deltas.pushBack(delta);
        posts.log_counts.pushBack(log_count);
        posts.last_pos_seen = pos;
        posts.has_last_pos_seen = true;
    }

    void testInsertDocEnd(Self::vector<DocEndPost> &doc_ends, uint32_t pos, uint32_t doc_num,
                          uint32_t &prev_pos, bool &has_prev) {
        const uint32_t delta = has_prev ? (pos - prev_pos) : pos;
        doc_ends.pushBack({delta, doc_num});
        prev_pos = pos;
        has_prev = true;
    }

    void buildExpectedChunkState(ExpectedChunkState &expected_state) {
        uint16_t file_num = 0;
        uint32_t file_index = 0;
        uint32_t num_links_in_chunk = 0;
        uint32_t num_tokens = 0;
        bool checkpoint_set = false;

        Self::vector<Self::string> indexed_links;
        std::unordered_set<uint64_t> anchor_text_check;
        std::unordered_map<std::string, uint32_t> num_links_to_page;
        Self::HashTable<Self::string, ExpectedAccumulatedLinkData> accumulated_data(
            [](const Self::string &a, const Self::string &b) { return a == b; },
            [](const Self::string &key) { return strHash(key); },
            config.expected_num_links_in_chunk * 2);

        std::cout << "[buildExpectedChunkState] Attempting read from bucket "
                  << static_cast<uint32_t>(config.bucket_id) << std::endl;
        while (true) {
            const uint16_t current_file_num = file_num;
            // gets the filepath for the bucket to read
            const auto &path =
                testGetBucketFilePath(config.read_folder, config.bucket_id, file_num++);

            if (!std::filesystem::exists(path.cstr()) ||
                !std::filesystem::is_regular_file(path.cstr())) {
                // no more files left to index for this bucket
                std::cout << kAnsiRed
                          << "[buildExpectedChunkState] out of files to read, stopping at: "
                          << path.cstr() << kAnsiReset << std::endl;
                break;
            }

            // initialize disk queue view of the file path
            DiskQueueViewer<ParsedHTMLDataView, uint32_t> viewer(path);
            std::cout << "[buildExpectedChunkState] DiskQueueViewer reading from filepath: "
                      << path.cstr() << std::endl;

            // advance the pointer into a file by the offset file_index
            viewer.adv(file_index);

            while (!viewer.done()) {
                auto entry = viewer.getNext();
                if (!entry.has_value()) {
                    break;
                }
                // use entry.value()
                auto &parsed_html = entry.value();
                const uint32_t doc_num = num_links_in_chunk + 1;
                const Self::string current_link(parsed_html.data.getLink());
                indexed_links.pushBack(current_link);
                expected_state.bloom_links.pushBack(
                    Self::string(parsed_html.data.link.data(), parsed_html.data.link.size()));

                for (auto &title_word : parsed_html.titleWords) {
                    testInsertPost(expected_state.dictionary, num_tokens++, doc_num,
                                   toStdString(appendTokenSuffix(title_word, TokenType::Title)));
                }
                for (auto &word : parsed_html.words) {
                    testInsertPost(expected_state.dictionary, num_tokens++, doc_num,
                                   std::string(word.data(), word.size()));
                }
                // Mirror IndexChunkWriter::insert(): each document reserves one extra token
                // position for the end-of-document marker.
                num_tokens++;
                ++file_index;

                for (const auto &outgoing_link : parsed_html.links) {
                    const uint64_t pair_hash = strHash(parsed_html.data.link, outgoing_link.URL);
                    const Self::string target_link(outgoing_link.URL.data(),
                                                   outgoing_link.URL.size());

                    if (!anchor_text_check.insert(pair_hash).second) {
                        num_links_to_page[toStdString(target_link)]++;
                        continue;
                    }

                    auto &target_data = accumulated_data[target_link];
                    target_data.static_ranking.num_incoming_links++;
                    const Self::string anchor_phrase = joinWithNull(outgoing_link.anchorText);
                    target_data.anchor_phrases[anchor_phrase]++;
                }

                auto &link_data = accumulated_data[current_link];
                IndexedLink tmp = createIndexedLink(parsed_html);
                link_data.static_ranking = std::move(tmp.data);

                link_data.title.reserve(parsed_html.titleWords.size());
                for (const auto &title_word : parsed_html.titleWords) {
                    link_data.title.pushBack(Self::string(title_word));
                }
                link_data.description.reserve(parsed_html.description.size());
                for (const auto &description_word : parsed_html.description) {
                    link_data.description.pushBack(Self::string(description_word));
                }

                num_links_in_chunk++;
                if (num_links_in_chunk == config.expected_num_links_in_chunk) {
                    expected_state.read_indices[config.bucket_id].file_num = current_file_num;
                    expected_state.read_indices[config.bucket_id].file_index = file_index;
                    checkpoint_set = true;
                    break;
                }
            }

            if (num_links_in_chunk == config.expected_num_links_in_chunk) {
                break;
            }
            file_index = 0; // reset the file offset
        }
        assert(checkpoint_set);

        uint32_t anchor_tokens = 0;
        DocumentNumber curr_doc = 0;
        uint32_t previous_anchor_doc_end_pos = 0;
        bool has_previous_anchor_doc_end = false;
        for (const auto &link : indexed_links) {
            auto *data = accumulated_data.Find(link);
            assert(data != nullptr);

            data->value.static_ranking.num_incoming_links = num_links_to_page[toStdString(link)];

            ExpectedLinkEntry expected_link;
            expected_link.link = link;
            expected_link.static_ranking = data->value.static_ranking;
            expected_link.title_words = data->value.title;
            expected_link.description_words = data->value.description;
            expected_state.links.pushBack(expected_link);

            auto &anchor_phrases = data->value.anchor_phrases;
            for (auto it = anchor_phrases.begin(); it != anchor_phrases.end(); ++it) {
                const Self::string &phrase = it->key;
                Self::vector<Self::string_view> words;
                const char *segment_start = phrase.cstr();
                const char *cursor = phrase.cstr();
                const char *phrase_end = phrase.cstr() + phrase.size();

                while (cursor <= phrase_end) {
                    if (cursor == phrase_end || *cursor == '\0') {
                        words.pushBack(Self::string_view(segment_start, cursor - segment_start));
                        segment_start = cursor + 1;
                    }
                    ++cursor;
                }

                const uint8_t log_count = static_cast<uint8_t>(std::log2(it->value));
                for (const auto &word : words) {
                    testInsertAnchorPost(
                        expected_state, anchor_tokens++, log_count,
                        toStdString(appendTokenSuffix(word, TokenType::AnchorText)));
                }
                ++anchor_tokens;
            }

            testInsertDocEnd(expected_state.anchor_doc_ends, anchor_tokens++, curr_doc++,
                             previous_anchor_doc_end_pos, has_previous_anchor_doc_end);
        }

        std::cout << "[buildHashMap] Successfully read from bucket "
                  << static_cast<uint32_t>(config.bucket_id) << "! HashMap succesfully built!"
                  << std::endl;
    }

    void verifyDictionaryFile(const BucketChunkTestCase &test_case,
                              const ExpectedDictionaryState &expected_state) {
        const auto filepath = testGetDictFilePath(config.write_folder, test_case.tier_name, 0);

        FILE *f = fopen(filepath.cstr(), "rb");
        if (f == nullptr) {
            throw std::runtime_error("failed to open dict file: " + std::string(filepath.cstr()));
        }

        DictionaryDiskHeader dict_header{};
        if (fread(&dict_header, sizeof(DictionaryDiskHeader), 1, f) != 1) {
            fclose(f);
            throw std::runtime_error("failed to read dict header: " + std::string(filepath.cstr()));
        }
        fclose(f);

        const size_t blob_offset =
            sizeof(DictionaryDiskHeader) + dict_header.doc_end_posting_list_bytes;
        Self::GenericHashFile dict(filepath.cstr(), blob_offset);
        const auto &blob = dict.Blob();

        for (const auto &kvp : expected_state.posting_list) {
            const auto &word = kvp.first;
            const auto &correct_posts = kvp.second;

            const Self::GenericSerialTuple *serial_tuple = blob->Find(word);
            if (serial_tuple == nullptr) {
                throw std::runtime_error("blob could not find word: " + word);
            }

            const auto *header =
                reinterpret_cast<const PostingListDiskHeader *>(serial_tuple->ValueDataPtr());
            assert(header->num_doc_occurrences == expected_state.doc_occurrences.at(word));
            assert(header->num_posts == correct_posts.size());

            PostingList pl = PostingList::ReadPostingList(serial_tuple->ValueDataPtr());
            const auto &blob_vec = pl.getPosts();
            assert(blob_vec.size() == correct_posts.size() &&
                   "blob post vector size does not match the correct size");
            assert(pl.getNumDocOccurrences() == expected_state.doc_occurrences.at(word));

            for (size_t i = 0; i < correct_posts.size(); i++) {
                if (blob_vec[i].delta != correct_posts[i]) {
                    std::cerr << "Mismatch on word: '" << word << "' at post index " << i
                              << ". Actual delta: " << blob_vec[i].delta
                              << ", Expected delta: " << correct_posts[i] << std::endl;
                }
                assert(blob_vec[i].delta == correct_posts[i] && "delta does not match");
            }
        }
    }

    Self::vector<DocEndPost> readDocEndPostingList(const char *buffer, size_t bytes) {
        assert(bytes >= sizeof(DocEndDiskHeader));

        const auto *header = reinterpret_cast<const DocEndDiskHeader *>(buffer);
        const char *ptr =
            buffer + sizeof(DocEndDiskHeader) + header->num_skip_nodes * sizeof(Index::SkipNode);
        const char *end = buffer + bytes;
        assert(ptr <= end);

        const Utf8 *utf8_ptr = reinterpret_cast<const Utf8 *>(ptr);
        const Utf8 *utf8_end = reinterpret_cast<const Utf8 *>(end);
        Self::vector<DocEndPost> doc_ends;
        for (uint32_t i = 0; i < header->num_posts; ++i) {
            doc_ends.pushBack(DocEndPost::readUTF8(&utf8_ptr, utf8_end));
        }
        return doc_ends;
    }

    Self::vector<AnchorTextPost> readAnchorPostingList(const Self::GenericSerialTuple *serial_tuple,
                                                       size_t expected_num_posts) {
        const auto *header =
            reinterpret_cast<const DocEndDiskHeader *>(serial_tuple->ValueDataPtr());
        const char *ptr = serial_tuple->ValueDataPtr() + sizeof(DocEndDiskHeader) +
                          header->num_skip_nodes * sizeof(Index::SkipNode);
        const char *end = reinterpret_cast<const char *>(serial_tuple) + serial_tuple->Length;

        const Utf8 *utf8_ptr = reinterpret_cast<const Utf8 *>(ptr);
        const Utf8 *utf8_end = reinterpret_cast<const Utf8 *>(end);
        Self::vector<AnchorTextPost> posts;
        for (size_t i = 0; i < expected_num_posts; ++i) {
            posts.pushBack(AnchorTextPost::readUTF8(&utf8_ptr, utf8_end));
        }
        return posts;
    }

    void verifyAnchorDictionaryFile(const BucketChunkTestCase &test_case,
                                    const ExpectedChunkState &expected_state) {
        const auto filepath =
            testGetAnchorDictFilePath(config.write_folder, test_case.tier_name, 0);

        FILE *f = fopen(filepath.cstr(), "rb");
        if (f == nullptr) {
            throw std::runtime_error("failed to open anchor dict file: " +
                                     std::string(filepath.cstr()));
        }

        AnchorDictionaryDiskHeader dict_header{};
        if (fread(&dict_header, sizeof(AnchorDictionaryDiskHeader), 1, f) != 1) {
            fclose(f);
            throw std::runtime_error("failed to read anchor dict header: " +
                                     std::string(filepath.cstr()));
        }

        std::vector<char> doc_end_buffer(dict_header.doc_end_posting_list_bytes);
        if (fread(doc_end_buffer.data(), 1, doc_end_buffer.size(), f) != doc_end_buffer.size()) {
            fclose(f);
            throw std::runtime_error("failed to read anchor dict doc end posting list: " +
                                     std::string(filepath.cstr()));
        }
        fclose(f);

        const auto actual_doc_ends =
            readDocEndPostingList(doc_end_buffer.data(), doc_end_buffer.size());
        assert(actual_doc_ends.size() == expected_state.anchor_doc_ends.size());
        for (size_t i = 0; i < expected_state.anchor_doc_ends.size(); ++i) {
            assert(actual_doc_ends[i].delta == expected_state.anchor_doc_ends[i].delta);
            assert(actual_doc_ends[i].doc_num == expected_state.anchor_doc_ends[i].doc_num);
        }

        const size_t blob_offset =
            sizeof(AnchorDictionaryDiskHeader) + dict_header.doc_end_posting_list_bytes;
        Self::GenericHashFile dict(filepath.cstr(), blob_offset);
        const auto &blob = dict.Blob();

        for (const auto &kvp : expected_state.anchor_posting_list) {
            const auto &word = kvp.first;
            const auto &expected_posts = kvp.second;

            const Self::GenericSerialTuple *serial_tuple = blob->Find(word);
            if (serial_tuple == nullptr) {
                throw std::runtime_error("anchor blob could not find word: " + word);
            }

            const auto actual_posts =
                readAnchorPostingList(serial_tuple, expected_posts.deltas.size());
            assert(actual_posts.size() == expected_posts.deltas.size());
            assert(actual_posts.size() == expected_posts.log_counts.size());

            for (size_t i = 0; i < actual_posts.size(); ++i) {
                assert(actual_posts[i].delta == expected_posts.deltas[i]);
                assert(actual_posts[i].log_count == expected_posts.log_counts[i]);
            }
        }
    }

    std::vector<ParsedLinkEntry> readLinksFile(const Self::string &filepath) {
        FILE *f = fopen(filepath.cstr(), "rb");
        if (f == nullptr) {
            throw std::runtime_error("failed to open links file: " + std::string(filepath.cstr()));
        }

        fseek(f, 0, SEEK_END);
        const long file_size = ftell(f);
        fseek(f, 0, SEEK_SET);

        std::vector<char> buffer(file_size);
        if (fread(buffer.data(), 1, buffer.size(), f) != buffer.size()) {
            fclose(f);
            throw std::runtime_error("failed to read links file: " + std::string(filepath.cstr()));
        }
        fclose(f);

        const char *cursor = buffer.data();
        const char *end = cursor + buffer.size();

        uint32_t magic = 0;
        std::memcpy(&magic, cursor, sizeof(uint32_t));
        cursor += sizeof(uint32_t);
        assert(magic == IndexChunkWriter::MAGIC_NUM);

        uint32_t num_links = 0;
        std::memcpy(&num_links, cursor, sizeof(uint32_t));
        cursor += sizeof(uint32_t);

        const size_t offsets_bytes = (num_links + 1) * sizeof(Fileoffset);
        assert(cursor + offsets_bytes <= end);
        const auto *offsets = reinterpret_cast<const Fileoffset *>(cursor);
        cursor += offsets_bytes;

        std::vector<ParsedLinkEntry> entries;
        entries.reserve(num_links);
        for (uint32_t i = 0; i < num_links; ++i) {
            const char *entry = buffer.data() + offsets[i];
            const char *entry_end = buffer.data() + offsets[i + 1];
            assert(entry < entry_end);

            // TODO: this is stale, no more size here
            uint8_t indexed_link_size = 0;
            std::memcpy(&indexed_link_size, entry, sizeof(uint8_t));
            entry += sizeof(uint8_t);
            assert(entry + indexed_link_size <= entry_end);

            ParsedLinkEntry parsed_entry;
            parsed_entry.link = IndexedLink::read(entry, entry + indexed_link_size);
            entry += indexed_link_size;

            uint8_t title_word_count = *reinterpret_cast<const uint8_t *>(entry++);
            for (uint8_t j = 0; j < title_word_count; ++j) {
                uint8_t word_len = *reinterpret_cast<const uint8_t *>(entry++);
                parsed_entry.title_words.pushBack(Self::string(entry, word_len));
                entry += word_len;
            }

            uint8_t description_word_count = *reinterpret_cast<const uint8_t *>(entry++);
            for (uint8_t j = 0; j < description_word_count; ++j) {
                uint8_t word_len = *reinterpret_cast<const uint8_t *>(entry++);
                std::cout << "WORD_LEN :" << word_len << std::endl;
                parsed_entry.description_words.pushBack(Self::string(entry, word_len));
                entry += word_len;
            }

            entries.push_back(std::move(parsed_entry));
        }

        return entries;
    }

    // TODO, we compare not the serialized StaticRankingData but a IndexedLinkView's data
    // ensure view versions are compatible
    void assertStaticRankingEqual(const StaticRankingData &actual,
                                  const StaticRankingData &expected) {
        assert(actual.packed.dist_from_seed() == expected.packed.dist_from_seed());
        assert(actual.packed.has_robots_file() == expected.packed.has_robots_file());
        assert(actual.packed.has_sitemap_file() == expected.packed.has_sitemap_file());
        assert(actual.desc_length == expected.desc_length);
        assert(actual.title_length == expected.title_length);
        assert(actual.num_incoming_links == expected.num_incoming_links);
        assert(actual.num_outgoing_links == expected.num_outgoing_links);
        assert(actual.num_header_tags == expected.num_header_tags);
        assert(actual.words_to_HTML_ratio == expected.words_to_HTML_ratio);
        assert(actual.unique_to_total_words_ratio == expected.unique_to_total_words_ratio);
        assert(actual.two_shingle_score == expected.two_shingle_score);
        assert(actual.three_shingle_score == expected.three_shingle_score);
    }

    void assertStringVectorsEqual(const Self::vector<Self::string> &actual,
                                  const Self::vector<Self::string> &expected) {
        assert(actual.size() == expected.size());
        for (size_t i = 0; i < expected.size(); ++i) {
            assert(actual[i] == expected[i]);
        }
    }

    void verifyLinksFile(const BucketChunkTestCase &test_case,
                         const ExpectedChunkState &expected_state) {
        const auto filepath = testGetLinksFilePath(config.write_folder, test_case.tier_name, 0);
        const auto actual_links = readLinksFile(filepath);

        assert(actual_links.size() == expected_state.links.size());
        for (size_t i = 0; i < expected_state.links.size(); ++i) {
            const auto &actual = actual_links[i];
            const auto &expected = expected_state.links[i];
            assert(actual.link.link == expected.link);
            assertStaticRankingEqual(actual.link.data, expected.static_ranking);
            assertStringVectorsEqual(actual.title_words, expected.title_words);
            assertStringVectorsEqual(actual.description_words, expected.description_words);
        }
    }

    void verifyBloomFile(const BucketChunkTestCase &test_case,
                         const ExpectedChunkState &expected_state) {
        const auto filepath = testGetBloomFilePath(config.write_folder, test_case.tier_name, 0);
        Bloomfilter bloom(filepath, bloom_size); // TODO: verify this num_obj here, idk
                                                 // where it even writes out in the test
        assert(bloom.count() == expected_state.bloom_links.size());
        for (const auto &link : expected_state.bloom_links) {
            assert(bloom.contains(link));
        }
    }

    void verifyReadIndicesFile(const BucketChunkTestCase &test_case,
                               const ExpectedChunkState &expected_state) {
        const auto filepath =
            testGetReadIndicesFilePath(config.write_folder, test_case.tier_name, 0);

        FILE *f = fopen(filepath.cstr(), "rb");
        if (f == nullptr) {
            throw std::runtime_error("failed to open read_indices file: " +
                                     std::string(filepath.cstr()));
        }

        std::array<BucketIndexNums, num_disc_buckets> actual_indices{};
        const size_t num_read =
            fread(actual_indices.data(), sizeof(BucketIndexNums), actual_indices.size(), f);
        fclose(f);

        std::cout << "[verifyReadIndicesFile]: " << std::endl;
        assert(num_read == actual_indices.size());
        for (size_t i = 0; i < actual_indices.size(); ++i) {
            const auto &actual = actual_indices[i];
            const auto &expected = expected_state.read_indices[i];
            std::cout << "      {From file: [file_num: " << std::setw(3) << actual.file_num
                      << ", file_index: " << std::setw(3) << actual.file_index
                      << "]; Expected: [file_num: " << std::setw(3) << expected.file_num
                      << ", file_index: " << std::setw(3) << expected.file_index << "]}"
                      << std::endl;

            assert(actual.file_num == expected.file_num);
            assert(actual.file_index == expected.file_index);

            if (i != test_case.bucket_id) {
                assert(actual.file_num == 0);
                assert(actual.file_index == 0);
            }
        }
    }

    TestConfig config;
};

int main(int argc, char *argv[]) {
    cxxopts::Options options("TestIndexer",
                             "Tests the indexer with one thread per tier - no concurrency");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("r,read", "Read folder storing documents", cxxopts::value<std::string>())
        ("w,write", "Write folder to store index chunks", cxxopts::value<std::string>())
        ("n,number", "Number of links per index chunk", cxxopts::value<uint32_t>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        std::cout << options.help() << std::endl;
        return 0;
    }
    const auto read_folder = result["read"].as<std::string>();
    const auto write_folder = result["write"].as<std::string>();

    // assert that the read and write folders do not have trailing '/'
    assert(!read_folder.empty() && read_folder.back() != '/');
    assert(!write_folder.empty() && write_folder.back() != '/');
    assert(read_folder != write_folder);

    if (read_folder == write_folder) {
        throw std::runtime_error(
            "[main] read_folder filepath cannot be the same as write_folder. try again.");
    }

    const auto num_links_per_chunk = result["number"].as<uint32_t>();

    TestConfig config(read_folder, write_folder, num_links_per_chunk);
    Test t1(config);
    t1.run();
}

/**
stop hashmap at num_links_per_chunk
compare hashmap against our dict.dat
*/
