/**
Simple example use case of disk_manager
*/
#include "cxxopts.hpp"
#include "ra_disk_queue.h"
#include <iostream>

int main(int argc, char *argv[]) {
    cxxopts::Options options("FrontierInit", "Builds a frontier folder");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Folder to init links to", cxxopts::value<std::string>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        std::cout << options.help() << std::endl;
        return 0;
    }
    const auto folder = result["folder"].as<std::string>();

}