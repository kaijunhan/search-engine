#include "GenericHashBlob.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "config.h"
#include "disk_queue_viewer.h"
#include "index_threads.h"
#include "index_types.h"
#include "indexer.h"
#include "parsed_html_data.h"
#include "types.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <cxxopts.hpp>
#include <filesystem>
#include <stdexcept>
#include <unordered_map>
#include <vector>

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
    const uint8_t bucket_id = 0;
    uint16_t file_num = 0;
    uint32_t file_index = 0;
    uint32_t num_tokens = 0;
    uint32_t num_links_in_chunk = 0;
    uint32_t expected_num_links_in_chunk = 2;
    Self::string read_folder;
    Self::string write_folder;

    TestConfig(const Self::string &rf, const Self::string &wf) {
        read_folder = rf;
        write_folder = wf;
    }

    void printTestConfig() {
        std::cout << "bucket id: " << static_cast<uint32_t>(bucket_id) << "\nfile_num: " << file_num
                  << "\nfile index: " << file_index << "\nnum_tokens: " << num_tokens
                  << "\nnum_links in chunk: " << num_links_in_chunk
                  << "\nexpected_num_links_in_chunk" << expected_num_links_in_chunk << std::endl;
    }
};

class Test {
  public:
    Test(TestConfig &config) : config(config) { config.printTestConfig(); }

    void run() {
        std::cout << "REMEMBER FOR THIS TO RUN WE NEED INDEX TO ONLY RUN ONE THREAD FOR ONE BUCKET "
                     "SINCE WE ARE TESTING ONLY ONE BUCKET - BUCKET ["
                  << static_cast<uint32_t>(config.bucket_id) << "]" << std::endl;

        buildHashMap();
        // compare hash map against the dict.dat
        // read from dict.dat from the write folder -> this is a generichashfile
        // call the read function for the dict.dat file and then compare
        // 1. size of each vector
        // 2. each posting list in the vector

        // TEST ONE CHUNK FIRST - we can maybe extend this to test multiple chunks later
        const auto &filepath = testGetDictFilePath(config.write_folder, 0);

        FILE *f = fopen(filepath.cstr(), "rb");
        if (f == nullptr) {
            throw std::runtime_error("failed to open dict file: " + std::string(filepath.cstr()));
        }

        DictionaryDiskHeader dict_header{};
        if (fread(&dict_header, sizeof(DictionaryDiskHeader), 1, f) != 1) {
            fclose(f);
            throw std::runtime_error("failed to read dict header: " +
                                     std::string(filepath.cstr()));
        }
        fclose(f);

        const size_t blob_offset =
            sizeof(DictionaryDiskHeader) + dict_header.doc_end_posting_list_bytes;
        Self::GenericHashFile dict(filepath.cstr(), blob_offset);
        const auto &blob = dict.Blob();

        for (auto &kvp : posting_list) {
            auto &word = kvp.first;
            auto &correct_posts = kvp.second;

            const Self::GenericSerialTuple *serial_tuple = blob->Find(word);
            if (serial_tuple == nullptr) {
                throw std::runtime_error("blob could not find word: " + word);
            }

            const auto *header =
                reinterpret_cast<const PostingListDiskHeader *>(serial_tuple->ValueDataPtr());
            assert(header->num_doc_occurrences == doc_occurrences[word]);
            assert(header->num_posts == correct_posts.size());

            // read back the PostingList from the serialized value
            PostingList pl = PostingList::ReadPostingList(serial_tuple->ValueDataPtr());
            auto &blob_vec = pl.getPosts();
            assert(blob_vec.size() == correct_posts.size() &&
                   "blob post vector size does not match the correct size");
            assert(pl.getNumDocOccurrences() == doc_occurrences[word]);

            // compare every delta to match
            for (size_t i = 0; i < correct_posts.size(); i++) {
                assert(blob_vec[i].delta == correct_posts[i]);
            }
        }
        std::cout << "ALL TESTS PASSED" << std::endl;
    }

  private:
    const Self::string testGetDictFilePath(const Self::string &write_folder, uint16_t chunk_num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "/%u/dict.dat", chunk_num);
        return write_folder + buf;
    }

    const Self::string testGetBucketFilePath(const Self::string &read_folder, uint8_t bucket_id,
                                             uint16_t file_num) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u/pages/chunk_%06u.dat", bucket_id, file_num);
        return read_folder + "/bucket_" + buf;
    }

    void testInsertPost(std::unordered_map<std::string, Self::vector<uint32_t>> &posting_list,
                        uint32_t pos, uint32_t doc_num, const std::string &word) {
        auto &posts = posting_list[word];
        const auto prev = posts.empty() ? 0 : posts.back();
        assert(pos - prev <= UINT32_MAX);
        posts.pushBack((pos - prev));

        auto [it, inserted] = last_doc_seen.emplace(word, doc_num);
        if (inserted || it->second != doc_num) {
            doc_occurrences[word]++;
            it->second = doc_num;
        }
    }

    void buildHashMap() {
        std::cout << "Reading from bucket " << static_cast<uint32_t>(config.bucket_id)
                  << std::endl;
        while (true) {
            // gets the filepath for the bucket to read
            const auto &path =
                testGetBucketFilePath(config.read_folder, config.bucket_id, config.file_num++);

            if (!std::filesystem::exists(path.cstr()) ||
                !std::filesystem::is_regular_file(path.cstr())) {
                // no more files left to index for this bucket
                std::cout << "out of files to read, stopping at: " << path.cstr() << std::endl;
                break;
            }

            // initialize disk queue view of the file path
            DiskQueueViewer<ParsedHTMLDataView, uint32_t> viewer(path);
            std::cout << "DiskQueueViewer reading from filepath: " << path.cstr() << std::endl;

            // advance the pointer into a file by the offset file_index
            viewer.adv(config.file_index);

            while (!viewer.done()) {
                auto entry = viewer.getNext();
                if (!entry.has_value()) {
                    break;
                }
                // use entry.value()
                auto &parsed_html = entry.value();
                const uint32_t doc_num = config.num_links_in_chunk + 1;

                for (auto &word : parsed_html.words) {
                    testInsertPost(posting_list, config.num_tokens++, doc_num,
                                   std::string(word.data(), word.size()));
                }
                config.num_links_in_chunk++;
                if (config.num_links_in_chunk == config.expected_num_links_in_chunk) {
                    return;
                }
            }
            config.file_index = 0; // reset the file offset
        }

    }

    TestConfig config;
    std::unordered_map<std::string, Self::vector<uint32_t>> posting_list;
    std::unordered_map<std::string, uint32_t> doc_occurrences;
    std::unordered_map<std::string, uint32_t> last_doc_seen;
};

int main() {

    const Self::string read_folder = "../../storage/test/crawler";
    const Self::string write_folder = "../../storage/test/index/S_tier";

    TestConfig config(read_folder, write_folder);
    Test *t1 = new Test(config);

    t1->run();
}

/**
stop hashmap at num_links_per_chunk
compare hashmap against our dict.dat
*/
