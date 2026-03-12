/**
 * Simple test for FrontierQueue
 */
#include "cxxopts.hpp"
#include "frontier_queue.h"
#include "types.h"
#include <iostream>
#include <string>
#include <vector>

using namespace std;

int main(int argc, char *argv[]) {
    cxxopts::Options options("FrontierTest", "Test a frontier folder");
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
    FrontierQueue &q = FrontierQueue::make(folder);
    if (result["set"].as<bool>()) {
        vector<LinkData> data;
        for (int i = 0; i < 1000; ++i) {
            data.emplace_back(static_cast<uint8_t>('a' + (i % 26)), "https://testurl.com");
        }
        for (const auto &d : data) {
            q.insert(d, static_cast<LinkTierList>(rand() % 5));
        }
    } else {
        for (const auto tier : q.subfolder_tiers) {
            cout << tier << ": ";
            while (q.size(tier)) {
                cout << q.get(tier) << '\n';
            }
            cout << endl;
        }
    }
}