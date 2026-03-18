#include "HtmlParser.h"
#include "crawler.h"
#include "frontier_queue.h"
#include "indexer.h"
#include "lock.h"
#include "types.h"
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <cxxopts.hpp>
#include <iostream>

using namespace std;
using namespace Self;

constexpr uint64_t MAX_FILES_CRAWLED = 1000000000;
constexpr uint64_t MAX_THREADS = 16;

std::atomic<uint64_t> links_crawled(0);

IndexChunkWriter indexer;

Mutex frontier_mutex;
Mutex indexer_mutex;

uint64_t writeout_num;
Self::string writeout_filepath;

void *worker_thread(void *arg) {
    /*
    Each worker runs while haven't crawled total amount AND there are still links
    left to crawl
    */

    FrontierQueue *frontier = reinterpret_cast<FrontierQueue *>(&arg);

    while (links_crawled < MAX_FILES_CRAWLED) {

        Self::string link;
        uint8_t link_distance;

        frontier_mutex.lock();
        // TODO: Consider using a CV here to wake up threads if need be
        if (frontier->size() > 0) {

            auto tier = get_tier(std::rand() % 100);

            auto front = frontier->get(tier);
            link = front.getLink();
            link_distance = front.getDist();
            links_crawled++;

            if (links_crawled % writeout_num == 0) {
                indexer_mutex.lock();
                indexer.write(writeout_filepath);
                indexer_mutex.unlock();
            }
        }
        frontier_mutex.unlock();

        if (!link.empty()) {
            Crawler crawler;
            auto crawl_result = crawler.crawl(link);

            // If there is some error while crawling, then we don't do anything
            if (crawl_result.size() == 0) {
                continue;
            }
            HtmlParser parser(crawl_result.cstr(), crawl_result.size());

            frontier_mutex.lock();
            for (auto &link_to_explore : parser.links) {
                const auto link_data = LinkData(link_distance + 1, link_to_explore.URL);
                frontier->insert(link_data, link_data.getLinkScore());
            }
            frontier_mutex.unlock();

            indexer_mutex.lock();
            indexer.insert(std::move(parser), LinkData(0, std::move(crawl_result)));
            indexer_mutex.unlock();
        }
    }
    return nullptr;
}

int main(int argc, char *argv[]) {

    // Seeding randomness
    std::srand(std::time(0));

    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Working Folder", cxxopts::value<std::string>())
        ("n,number", "Number of links for this index chunk", cxxopts::value<int>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        std::cout << options.help() << std::endl;
        return 0;
    }

    const auto folder = result["folder"].as<std::string>();
    const auto num_links = result["number"].as<int>();

    auto &queue = FrontierQueue::make(folder);

    pthread_t worker_threads[MAX_THREADS];
    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        pthread_create(worker_threads + i, NULL, worker_thread, &queue);
    }

    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        pthread_join(worker_threads[i], NULL);
    }

    return 0;
}