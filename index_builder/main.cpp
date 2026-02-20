#include "HtmlParser.h"
#include "crawler.h"
#include "indexer.h"
#include <cxxopts.hpp>
#include "frontier_queue.h"
#include "common/multithreading/lock.h"
#include <fstream>
#include <iostream>


using namespace std;


constexpr uint64_t MAX_FILES_CRAWLED = 1000000000;
constexpr uint64_t MAX_THREADS = 16;

AtomicPrimitive<uint64_t> links_crawled(0);
Mutex queue_mutex;

void worker_thread(FrontierQueue *queue) {
    /*
    Each worker runs while haven't crawled total amount AND there are still links
    left to crawl    
    */

    while(links_crawled.get()) {

        std::string link;
        uint8_t link_distance;
        
        queue_mutex.lock();
        //TODO: Consider using a CV here to wake up threads if need be
        if(queue->size() > 0) {
            auto front = queue->get();
            link = front.getLink();
            link_distance = front.getDist();
            links_crawled += 1;

            //TODO: Flush when hitting a writeout number
            // if() {

            // }
            
        }
        queue_mutex.unlock();

        if(!link.empty()) {
            Crawler crawler;
            auto crawl_result = crawler.crawl(link);
            if(!crawl_result.has_value()) {
                continue;
            }
            HtmlParser parser(crawl_result.value().c_str(), crawl_result.value().size());

            queue_mutex.lock();
            for(auto &link_to_explore : parser.links) {
                const auto link_data = LinkData(link_distance+1, link_to_explore.URL);
                queue->insert(link_data);
            }
            queue_mutex.unlock();

        }
        

        
    }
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
        queue.insert(LinkData{0, link});
    }
    seedFile.close();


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