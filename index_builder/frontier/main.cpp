/**
 * Simple file to take seed list and init a frontier folder
 */
#include "cxxopts.hpp"
#include "frontier_queue.h"
#include <fstream>
#include <iostream>
#include <string>

int main(int argc, char *argv[]) {
    cxxopts::Options options("FrontierInit", "Builds a frontier folder");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Folder to init links to", cxxopts::value<std::string>())
        ("s,seed", "Initial seed list", cxxopts::value<std::string>())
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

    LinkData data{
        .dist_from_seed = 0,
        .link = "",
    };
    while (seedFile >> data.link) {
        // Process each string from the seed file
        queue.insert(data);
    }
    seedFile.close();
}