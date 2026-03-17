#include "frontier_queue.h"
#include "disk_queue.h"
#include "smart_ptr/smart_ptr.h"
#include "types.h"
#include <cassert>
#include <memory>
#include <stdexcept>
#include <unordered_map>

FrontierQueue &FrontierQueue::make(const std::string &folder) {
    static struct stat st;
    if (stat(folder.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
        throw std::runtime_error("Frontier folder does not exist\n");
    }
    static std::unordered_map<std::string, std::unique_ptr<FrontierQueue>> queue_list;
    if (!queue_list.contains(folder)) {
        queue_list[folder] = std::unique_ptr<FrontierQueue>(new FrontierQueue(folder));
    }
    return *queue_list[folder];
}

FrontierQueue::FrontierQueue(const std::string &path) : _size(0), folder(path) {
    // create subfolders if not present
    static struct stat st;
    for (const auto &subfolder_tier : subfolder_tiers) {
        const std::string subfolder_path = path + "/" + toString(subfolder_tier);
        if (stat(subfolder_path.c_str(), &st) != 0) {
            // Does not exist
            if (mkdir(subfolder_path.c_str(), 0755) != 0) {
                throw std::runtime_error("Failed to create directory: " + subfolder_path);
            }
        } else if (S_ISREG(st.st_mode)) { // is regular file
            if (unlink(subfolder_path.c_str()) != 0) {
                throw std::runtime_error("Failed to remove file: " + subfolder_path);
            }
            if (mkdir(subfolder_path.c_str(), 0755) != 0) {
                throw std::runtime_error("Failed to create directory: " + subfolder_path);
            }
        }
        queues[static_cast<int>(subfolder_tier)] = Self::UniquePtr<DiskQueue>::make(subfolder_path);
        _size += queues[static_cast<int>(subfolder_tier)]->size();
    }
}

void FrontierQueue::insert(const LinkData &data, const LinkTierList tier) {
    queues[static_cast<int>(tier)]->push_back(data);
    _size++;
}

LinkData FrontierQueue::get(const LinkTierList tier) {
    assert(size(tier) > 0);
    _size--;
    return queues[static_cast<int>(tier)]->pop_front();
}