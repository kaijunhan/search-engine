/**
Simple example use case of disk_manager
*/
#include "cxxopts.hpp"
#include "disk_queue.h"
#include <iostream>
#include <vector>

using namespace std;

int main(int argc, char *argv[]) {
    cxxopts::Options options("FrontierInit", "Builds a frontier folder");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Folder to init links to", cxxopts::value<std::string>())
        ("s,set", "whether to set or retrieve values", cxxopts::value<bool>()->default_value("false"))
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        std::cout << options.help() << std::endl;
        return 0;
    }
    const auto folder = result["folder"].as<std::string>();
    DiskQueue q(folder);
    if (result["set"].as<bool>()) {
        vector<LinkData> data;
        for (int i = 0; i < 1000; ++i) {
            data.emplace_back(static_cast<uint8_t>('a' + (i % 26)), "https://testurl.com");
        }
        for (const auto &d : data) {
            q.push_back(d);
        }
    } else {
        while (q.size()) {
            cout << q.pop_front();
        }
    }
}