#include "HtmlParser.h"
#include "crawler.h"
#include "indexer.h"
#include <cxxopts.hpp>
#include <iostream>

using namespace std;

int main(int argc, char *argv[]) {
    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,frontier", "Current frontier of links", cxxopts::value<std::string>())
        ("c,crawled", "Links already crawled", cxxopts::value<std::string>())
        ("o,output", "Output folder", cxxopts::value<std::string>())
        ("n,number", "Number of links for this index chunk", cxxopts::value<int>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        std::cout << options.help() << std::endl;
        return 0;
    }

    Crawler crawler;
    auto crawl_result = crawler.crawl("https://www.eecs.umich.edu/courses/eecs570/pa/1/assignment.html");

    if(!crawl_result.has_value()) {
        std::cerr << "An error occurred somewhere" << std::endl;
        return -1;
    }

    for(auto &i : crawl_result.value()) {
        std::cerr << i;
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