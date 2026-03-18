#include "frontier_queue.h"
#include "HashTable.h"
#include "disk_queue.h"
#include "smart_ptr/smart_ptr.h"
#include "types.h"
#include <cassert>
#include <stdexcept>

FrontierQueue &FrontierQueue::make(const Self::string &folder) {
    static struct stat st;
    if (stat(folder.cstr(), &st) == 0 && S_ISREG(st.st_mode)) {
        throw std::runtime_error("Frontier folder does not exist\n");
    }
    static Self::HashTable<Self::string, Self::UniquePtr<FrontierQueue>> queue_list(
        [](const Self::string &a, const Self::string &b) { return a == b; },
        [](const Self::string &key) { return key.hash(); }, 32);
    if (queue_list.Find(folder) == nullptr) {
        queue_list[folder] = Self::UniquePtr<FrontierQueue>::make(folder);
    }
    return *queue_list[folder];
}

FrontierQueue::FrontierQueue(const Self::string &path) : _size(0), folder(path) {
    // create subfolders if not present
    static struct stat st;
    for (const auto &subfolder_tier : subfolder_tiers) {
        const Self::string subfolder_path = path + "/" + toString(subfolder_tier);
        if (stat(subfolder_path.cstr(), &st) != 0) {
            // Does not exist
            if (mkdir(subfolder_path.cstr(), 0755) != 0) {
                throw std::runtime_error(("Failed to create directory: " + subfolder_path).cstr());
            }
        } else if (S_ISREG(st.st_mode)) { // is regular file
            if (unlink(subfolder_path.cstr()) != 0) {
                throw std::runtime_error(("Failed to remove file: " + subfolder_path).cstr());
            }
            if (mkdir(subfolder_path.cstr(), 0755) != 0) {
                throw std::runtime_error(("Failed to create directory: " + subfolder_path).cstr());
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