#include "frontier_queue.h"
#include <memory>
#include <stdexcept>
#include <unordered_map>

FrontierQueue &FrontierQueue::make(const fs::path &folder) {
    if (!fs::exists(folder) && fs::is_regular_file(folder)) {
        throw std::runtime_error("Frontier folder does not exist\n");
    }
    static std::unordered_map<std::string, std::unique_ptr<FrontierQueue>> queue_list;
    if (!queue_list.contains(folder)) {
        queue_list[folder] = std::unique_ptr<FrontierQueue>(new FrontierQueue(folder));
    }
    return *queue_list[folder];
}

FrontierQueue::FrontierQueue(const fs::path &path) : folder(path) {
    // create subfolders if not present
    for (const auto &subfolder : subfolders) {
        fs::path subfolder_path = folder / subfolder;
        if (fs::exists(subfolder_path)) {
            if (fs::is_regular_file(subfolder_path)) {
                fs::remove(subfolder_path);
            } else if (fs::is_directory(subfolder_path)) {
                continue;
            }
        }
        fs::create_directory(subfolder_path);
    }
}

void FrontierQueue::insert(const LinkData &data) {}

LinkData FrontierQueue::get() {}