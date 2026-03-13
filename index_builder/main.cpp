#include "HtmlParser.h"
#include "crawler.h"
#include "frontier_queue.h"
#include "indexer.h"
#include "lock.h"
#include "types.h"
#include <atomic>
#include <cxxopts.hpp>
#include <fstream>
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
std::string writeout_filepath;

void *worker_thread(void *arg) {
    /*
    Each worker runs while haven't crawled total amount AND there are still links
    left to crawl
    */

    FrontierQueue *frontier = reinterpret_cast<FrontierQueue *>(&arg);

    while (links_crawled < MAX_FILES_CRAWLED) {

        std::string link;
        uint8_t link_distance;

        frontier_mutex.lock();
        // TODO: Consider using a CV here to wake up threads if need be
        if (frontier->size() > 0) {
            auto front = frontier->get(
                LinkTierList::S_tier); // TODO: we only get S_tier here but probably want to get
                                       // from each tier at some probability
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
            if (!crawl_result.has_value()) {
                continue;
            }
            HtmlParser parser(crawl_result.value().c_str(), crawl_result.value().size());

            frontier_mutex.lock();
            for (auto &link_to_explore : parser.links) {
                const auto link_data = LinkData(link_distance + 1, link_to_explore.URL);
                frontier->insert(link_data, link_data.getLinkScore());
            }
            frontier_mutex.unlock();

            indexer_mutex.lock();
            indexer.insert(
                std::move(parser),
                LinkData(
                    0, std::move(
                           crawl_result.value()))); // TODO: not sure if its safe to move underlying
                                                    // of optional: consider not using optional
            indexer_mutex.unlock();
        }
    }
    return nullptr;
}

int main(int argc, char *argv[]) {
    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    /*
    1.) Accept folder for storing frontier and index
    */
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
    auto &queue = FrontierQueue::make(folder);

    const auto seed = result["seed"].as<std::string>();
    std::ifstream seedFile(seed);
    if (!seedFile.is_open()) {
        std::cerr << "Failed to open seed file: " << seed << std::endl;
        return 1;
    }

    std::string link;
    while (seedFile >> link) {
        // Process each string from the seed file
        queue.insert(LinkData{0, link}, LinkTierList::S_tier);
    }
    seedFile.close();

    pthread_t worker_threads[MAX_THREADS];
    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        pthread_create(worker_threads + i, NULL, worker_thread, &queue);
    }

    // Only end main() function when all threads have finished running
    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        pthread_join(worker_threads[i], NULL);
    }

    return 0;

    /*

    Input:
    Current Frontier, Links Crawled, Output folder (for index build path)

    State - Protected by Mutexes:

    frontier - queue of links to be crawled
    crawled - list of links that are crawled, use the size of crawled list - 1 to get doc_index
    index_queue - queue that stores html parsed objects for the indexer to pull from


    Functionality:

    spawn a thread that for each link in the frontier calls run() function - main thread
    main thread calls Indexer.Write() function after 'x' amount of links crawled

    run() - child threads
    {
        Pop off link from frontier
        Crawl specific link and get HTML page
        Parse HTML page using HTMLParser object
        Store links crawled in the crawled list
        Extract links from HTMLParser object and add to frontier if link is good (static ranking)
        Push (HTMLParse obj, int doc_index) to index_queue
    }

    spawn a thread that for each entry in index_queue, call Indexer.Build() function - daemon thread
    because in a while true loop

    */
}