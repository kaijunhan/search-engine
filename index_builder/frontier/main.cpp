/**
 * Simple file to take seed list and init a frontier folder
 */
#include "StringLib.h"
#include "cxxopts.hpp"
#include "frontier_queue.h"
#include "types.h"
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
    const auto folder = Self::string(result["folder"].as<std::string>());
    const auto seed = Self::string(result["seed"].as<std::string>());

    auto &queue = FrontierQueue::make(folder);

    int fd = open(seed.cstr(), O_RDONLY);
    if (fd == -1) {
        std::cerr << "Failed to open seed file: " << seed << std::endl;
        return 1;
    }

    struct stat st;
    fstat(fd, &st);
    size_t filesize = st.st_size;
    char *data = static_cast<char *>(mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0));
    close(fd);

    if (data == MAP_FAILED) {
        std::cerr << "Failed to mmap seed file" << std::endl;
        return 1;
    }

    char *cur = data;
    char *end = data + filesize;
    while (cur < end) {
        while (cur < end && std::isspace(*cur)) {
            ++cur;
        }

        char *token_start = cur;
        while (cur < end && !std::isspace(*cur))
            ++cur;

        if (cur > token_start) {
            queue.insert(LinkData{0, Self::string(token_start, cur - token_start)},
                         LinkTierList::S_tier);
        }
    }

    munmap(data, filesize);
}