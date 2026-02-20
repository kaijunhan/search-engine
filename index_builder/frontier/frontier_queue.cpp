#include "frontier_queue.h"
#include "disk_queue.h"
#include <cassert>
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
    for (const auto &subfolder_tier : subfolder_tiers) {
        const fs::path subfolder_path = folder / toString(subfolder_tier);
        if (!fs::exists(subfolder_path)) {
            fs::create_directory(subfolder_path);
        } else if (fs::is_regular_file(subfolder_path)) {
            fs::remove(subfolder_path);
            fs::create_directory(subfolder_path);
        }
        queues[static_cast<int>(subfolder_tier)] = std::make_unique<DiskQueue>(subfolder_path);
        _size += queues[static_cast<int>(subfolder_tier)]->size();
    }
}

void FrontierQueue::insert(const LinkData &data) {
    auto tier = data.getLinkScore();
    queues[static_cast<int>(tier)]->push_back(data);
    _size++;
}

LinkData FrontierQueue::get() {
    assert(_size > 0);
    for (const auto &subfolder_tier : subfolder_tiers) {
        const auto index = static_cast<int>(subfolder_tier);
        if (queues[index]->size()) {
            _size--;
            return queues[index]->pop_front();
        }
    }
    throw std::runtime_error("No elements present in queue");
}